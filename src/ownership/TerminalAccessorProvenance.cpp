// fix #3302 / #8496 (spec §29.11 "The terminal-accessor provenance warning",
// §29.2 "Iterator yield ownership", v0.360): see the header for the rule.
//
// THE TRACE. From the receiver of a class-element terminal accessor call the
// pass follows the receiver's provenance backwards, statically and within
// one body:
//   * through the element-preserving DEFERRED lazy operators, callback-free
//     (`Take`, `Skip`, `Reverse`, `Distinct`) and callback-taking (`Where`,
//     `TakeWhile`, `SkipWhile`, `OrderBy`, `OrderByDescending`, `ThenBy`,
//     `ThenByDescending`) alike — §29.11: "followed through the deferred lazy
//     operators, callback-free and callback-taking alike";
//   * through the two PASS-THROUGH nodes §29.11 names: a materializer result
//     (`ToArray()`, `ToSet()`) and an `IGrouping` bound as the iteration
//     variable of a `for` whose source expression is a `GroupBy(...)` call;
//   * through a local binding that is initialized once and never reassigned
//     (`using var probes := Mint(3); probes.First()`);
// and it stops at a ROOT: a CALL that resolves directly (not through a
// function value or virtual dispatch) to an iterator method declared in this
// compilation unit whose declared return is the borrowing `IEnumerable<T>`.
// Every other receiver shape is one of §29.11's silent roots (a concrete
// collection, a parameter, a field, an unresolvable call) and draws nothing.
//
// THE YIELD SUMMARY (§29.2's three-valued summary). Each `yield return E` of
// the root is ENUMERATOR-OWNED when E is a fresh owned producer (`new`, an
// `owned`-returning call) or a `move` result — the MINTING arm — or an
// unmarked read of a NAME the iterator's own frame owns: an `owned`
// parameter, or a local (`var` or `using var`) initialized from a fresh
// owned producer or a `move` — the ADOPTING arm. Ownership of the binding is
// the operative fact, not its spelling (§29.11): a `using var` initialized
// from a borrow, an iteration variable, a field, or an indexer read is a
// re-borrow. None enumerator-owned → silent; all → the fault is stated as
// certain; mixed → the element "may not survive the call".
//
// RECORDED UNDER-APPROXIMATIONS (each a silence, never a false positive):
//   * `Select`/`SelectMany`/`Zip` change the element, and `Concat`/`Union`/
//     `Intersect`/`Except` add a second source; the trace stops at them.
//   * `ToDictionary(...)`'s element is a `KeyValuePair` value, which §29.11
//     makes a stop ("at a value ... element type both remain stops").
//   * A local reassigned anywhere in the unit is not followed; a local with
//     no initializer that becomes owned by assignment does not adopt.
//   * Reachability of a `yield` is not computed: every `yield return` in the
//     body counts as reachable.
//   * The element type must be a class or interface (a value, `string` or
//     `Type` element produces no borrow, §29.11's last silent row); a generic
//     type parameter element is not substituted.
// THE OVER-WARN §29.11 STATES (an adopting yield whose binding is
// transferred out of the frame after the yield, `yield return d;
// sink.Add(move d);`) is kept on purpose: the predicate is keyed on the
// receiver's provenance, not on which accessor consumes it.

#include "ownership/TerminalAccessorProvenance.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include "ast/Node.hpp"
#include "common/OwnershipFacts.hpp"
#include "ownership/StmtWalker.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"
#include "support/Diagnostic.hpp"

namespace bezel::ownership {

namespace {

enum class YieldSummary { NoEnumeratorOwned, AllEnumeratorOwned, Mixed };

// §29.11's class-element terminal accessors, with the arities the rule
// admits: the predicate forms of the First/Last/Single family, ElementAt's
// index (no predicate analogue), the NO-SELECTOR Min/Max forms, and the
// two-argument `Aggregate(seed, fold)`.
bool isTerminalAccessor(std::string_view m, std::size_t nargs) {
    if (m == "First" || m == "FirstOrNull" || m == "Last" ||
        m == "LastOrNull" || m == "Single" || m == "SingleOrNull")
        return nargs <= 1;
    if (m == "ElementAt" || m == "ElementAtOrNull") return nargs == 1;
    if (m == "Min" || m == "Max" || m == "MinOrNull" || m == "MaxOrNull")
        return nargs == 0;
    if (m == "Aggregate") return nargs == 2;
    return false;
}

// The element-preserving deferred lazy operators (stdlib §5) and the two
// materializers whose slots borrow the enumerated elements (§28.11).
bool isElementPreservingPassThrough(std::string_view m) {
    return m == "Where" || m == "TakeWhile" || m == "SkipWhile" ||
           m == "OrderBy" || m == "OrderByDescending" || m == "ThenBy" ||
           m == "ThenByDescending" || m == "Take" || m == "Skip" ||
           m == "Reverse" || m == "Distinct" || m == "ToArray" ||
           m == "ToSet";
}

bool hasModifier(const std::vector<std::string_view>& mods,
                 std::string_view m) {
    return std::find(mods.begin(), mods.end(), m) != mods.end();
}

// §29.11: "Any receiver whose element type is value, `string`, or
// runtime-managed" stays silent — only a class or interface element is a
// borrow.
bool isClassOrInterfaceElement(const sema::TypeRef* t) {
    if (!t || t->kind != sema::TypeRef::Kind::Named || !t->declaration)
        return false;
    const auto k = t->declaration->kind;
    if (k != ast::TypeDeclKind::Class && k != ast::TypeDeclKind::Interface)
        return false;
    const std::string_view h = t->headName();
    return h != "string" && h != "String" && h != "Type";
}

bool isMoveResult(const ast::Expr* e) {
    if (!e) return false;
    if (dynamic_cast<const ast::MarkedTransferExpr*>(e)) return true;
    const auto* ue = dynamic_cast<const ast::UnaryExpr*>(e);
    return ue && ue->op == "move";
}

class Pass {
public:
    explicit Pass(sema::SemaContext& ctx) : ctx_(ctx) {}

    void run(const ast::SourceFile& src) {
        // Phase 1 records every reassigned local, so the trace never follows
        // an initializer that a later assignment replaced.
        collecting_ = true;
        walkUnit(src);
        collecting_ = false;
        walkUnit(src);
    }

private:
    sema::SemaContext& ctx_;
    bool collecting_ = false;
    std::unordered_set<const sema::Symbol*> reassigned_;
    std::unordered_map<const ast::MethodDecl*, YieldSummary> summaries_;

    // --- the unit walk ------------------------------------------------------

    void walkUnit(const ast::SourceFile& src) {
        for (const auto& td : src.topDecls) {
            if (auto* t = dynamic_cast<const ast::TypeDecl*>(td.get()))
                walkType(*t);
            else if (auto* ext = dynamic_cast<const ast::ExtensionDecl*>(td.get()))
                for (const auto& m : ext->members) walkMember(m.get());
        }
    }

    void walkType(const ast::TypeDecl& t) {
        for (const auto& m : t.members) walkMember(m.get());
    }

    void walkBody(const std::vector<std::unique_ptr<ast::Stmt>>& body) {
        for (const auto& s : body)
            if (s) forEachNestedStmt(*s, [this](const ast::Stmt& st) { stmt(st); });
    }

    void walkMember(const ast::Member* m) {
        if (!m) return;
        if (auto* md = dynamic_cast<const ast::MethodDecl*>(m)) {
            expr(md->exprBody.get());
            walkBody(md->stmts);
        } else if (auto* cd = dynamic_cast<const ast::ConstructorDecl*>(m)) {
            walkBody(cd->body);
        } else if (auto* dd = dynamic_cast<const ast::DestructorDecl*>(m)) {
            walkBody(dd->body);
        } else if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(m)) {
            expr(pd->exprBody.get());
            expr(pd->autoInitializer.get());
            for (const auto& acc : pd->accessors) {
                expr(acc.exprBody.get());
                walkBody(acc.stmts);
            }
        } else if (auto* fd = dynamic_cast<const ast::FieldDecl*>(m)) {
            expr(fd->initializer.get());
        } else if (auto* nt = dynamic_cast<const ast::NestedTypeMember*>(m)) {
            if (nt->decl) walkType(*nt->decl);
        }
    }

    // The statement's OWN expressions; nested statement lists are reached by
    // forEachNestedStmt.
    void stmt(const ast::Stmt& s) {
        if (auto* ld = dynamic_cast<const ast::LocalDecl*>(&s)) {
            expr(ld->initializer.get());
        } else if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(&s)) {
            expr(lc->value.get());
        } else if (auto* lt = dynamic_cast<const ast::LocalTypeDecl*>(&s)) {
            if (lt->decl) walkType(*lt->decl);
        } else if (auto* r = dynamic_cast<const ast::ReturnStmt*>(&s)) {
            expr(r->value.get());
        } else if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(&s)) {
            expr(es->expr.get());
        } else if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s)) {
            if (collecting_)
                if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(
                        as->target.get()))
                    if (sema::Symbol* sym = ctx_.exprSymbol(*id))
                        reassigned_.insert(sym);
            expr(as->target.get());
            expr(as->value.get());
        } else if (auto* ts = dynamic_cast<const ast::ThrowStmt*>(&s)) {
            expr(ts->value.get());
        } else if (auto* is = dynamic_cast<const ast::IfStmt*>(&s)) {
            expr(is->ifBranch.condition.get());
            for (const auto& br : is->elifBranches) expr(br.condition.get());
        } else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(&s)) {
            expr(ws->condition.get());
        } else if (auto* fs = dynamic_cast<const ast::ForStmt*>(&s)) {
            expr(fs->iterable.get());
            expr(fs->withExpr.get());
        } else if (auto* inc = dynamic_cast<const ast::IncrementStmt*>(&s)) {
            expr(inc->target.get());
        } else if (auto* ds = dynamic_cast<const ast::DiscardStmt*>(&s)) {
            expr(ds->value.get());
        } else if (auto* ys = dynamic_cast<const ast::YieldStmt*>(&s)) {
            expr(ys->value.get());
        } else if (auto* tr = dynamic_cast<const ast::TryStmt*>(&s)) {
            for (const auto& c : tr->catches) expr(c.guard.get());
        } else if (auto* cs = dynamic_cast<const ast::CaseStmt*>(&s)) {
            expr(cs->scrutinee.get());
            for (const auto& arm : cs->arms) {
                expr(arm.guard.get());
                expr(arm.exprBody.get());
            }
        }
    }

    void expr(const ast::Expr* e) {
        if (!e) return;
        if (auto* c = dynamic_cast<const ast::CallExpr*>(e)) {
            if (!collecting_) checkAccessorCall(*c);
            expr(c->callee.get());
            for (const auto& a : c->args) expr(a.value.get());
            return;
        }
        if (auto* m = dynamic_cast<const ast::MemberAccessExpr*>(e)) {
            expr(m->target.get()); return; }
        if (auto* m = dynamic_cast<const ast::NullCondMemberExpr*>(e)) {
            expr(m->target.get()); return; }
        if (auto* c = dynamic_cast<const ast::NullCondCallExpr*>(e)) {
            expr(c->callee.get());
            for (const auto& a : c->args) expr(a.value.get());
            return; }
        if (auto* ix = dynamic_cast<const ast::IndexExpr*>(e)) {
            expr(ix->target.get());
            for (const auto& a : ix->indices) expr(a.value.get());
            return; }
        if (auto* b = dynamic_cast<const ast::BinaryExpr*>(e)) {
            expr(b->left.get()); expr(b->right.get()); return; }
        if (auto* u = dynamic_cast<const ast::UnaryExpr*>(e)) {
            expr(u->operand.get()); return; }
        if (auto* p = dynamic_cast<const ast::PostfixBangExpr*>(e)) {
            expr(p->operand.get()); return; }
        if (auto* t = dynamic_cast<const ast::TypeTestExpr*>(e)) {
            expr(t->operand.get()); return; }
        if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(e)) {
            expr(c->condition.get()); expr(c->thenValue.get());
            expr(c->elseValue.get()); return; }
        if (auto* t = dynamic_cast<const ast::ThrowExpr*>(e)) {
            expr(t->operand.get()); return; }
        if (auto* r = dynamic_cast<const ast::RangeExpr*>(e)) {
            expr(r->lo.get()); expr(r->hi.get()); expr(r->step.get());
            return; }
        if (auto* n = dynamic_cast<const ast::NewExpr*>(e)) {
            for (const auto& a : n->args) expr(a.value.get());
            return; }
        if (auto* w = dynamic_cast<const ast::WithExpr*>(e)) {
            expr(w->source.get());
            for (const auto& a : w->assigns) expr(a.value.get());
            return; }
        if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(e)) {
            for (const auto& el : cl->elements) expr(el.get());
            for (const auto& k : cl->keys) expr(k.get());
            return; }
        if (auto* is = dynamic_cast<const ast::InterpolatedStringExpr*>(e)) {
            for (const auto& part : is->parts) expr(part.expr.get());
            return; }
        if (auto* ce = dynamic_cast<const ast::CaseExpr*>(e)) {
            expr(ce->scrutinee.get());
            for (const auto& arm : ce->arms) {
                expr(arm.guard.get());
                expr(arm.exprBody.get());
                walkBody(arm.stmts);
            }
            return; }
        if (auto* l = dynamic_cast<const ast::LambdaExpr*>(e)) {
            expr(l->exprBody.get());
            walkBody(l->stmts);
            return; }
        if (auto* bx = dynamic_cast<const ast::BindExpr*>(e)) {
            for (const auto& cl : bx->clauses)
                if (cl) stmt(*cl);
            expr(bx->body.get());
            return; }
        // Literals and other leaves: nothing to do.
    }

    // --- the accessor check ---------------------------------------------

    void checkAccessorCall(const ast::CallExpr& call) {
        const auto* ma =
            dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
        if (!ma || !ma->target) return;
        if (!isTerminalAccessor(ma->member, call.args.size())) return;
        // A user-declared member or extension of the same name is not the
        // stdlib §5 accessor.
        if (declaredUserMethod(ctx_.exprSymbol(*call.callee))) return;

        const sema::MethodSymbol* root = traceRoot(ma->target.get(), 0);
        if (!root) return;
        const YieldSummary sum = summary(*iteratorBody(*root));
        if (sum == YieldSummary::NoEnumeratorOwned) return;

        const std::string acc(ma->member);
        const std::string iter(root->name);
        // The section citation leads, so the three-valued wording that
        // follows reads as the §29.11 verdict.
        std::string msg = "§29.11 terminal-accessor provenance: `" + acc +
                          "` over the iterator `" + iter + "` ";
        if (sum == YieldSummary::AllEnumeratorOwned) {
            msg +=
                "returns a borrow of an element that the iterator's own "
                "enumerator owns (every reachable yield of `" + iter +
                "` is enumerator-owned, §29.2), and the accessor disposes "
                "that enumerator before it returns: the result is dead on "
                "arrival, and a later use faults (checked disposal mode, "
                "§28.2)";
        } else {
            msg +=
                "returns a borrow that may not survive the call: some of `" +
                iter + "`'s reachable yields are enumerator-owned (§29.2), "
                "and the accessor disposes the enumerator before it returns";
        }
        msg +=
            "; consume each element inside a `for` body that borrows it, or "
            "give the elements an owner (an owning enumeration return type, "
            "§29.3) — materializing first with `ToArray()`/`ToSet()` is not a "
            "remedy, its slots borrow the same elements";
        ctx_.diagnostics().report(Severity::Warning, call.span.begin, msg);
    }

    // A method the user DECLARED in this unit: a stdlib §5 member is
    // synthesized (prelude) or imported and has no same-unit body.
    bool declaredUserMethod(const sema::Symbol* s) const {
        const auto* ms = dynamic_cast<const sema::MethodSymbol*>(s);
        if (!ms || !ms->decl) return false;
        if (ms->parent && (ms->parent->isSynthesizedPrelude ||
                           ctx_.isImported(ms->parent)))
            return false;
        return true;
    }

    // The receiver's root iterator, or null for every silent root (§29.11's
    // exhaustive silent list).
    const sema::MethodSymbol* traceRoot(const ast::Expr* e, int depth) {
        if (!e || depth > 64) return nullptr;
        if (auto* call = dynamic_cast<const ast::CallExpr*>(e)) {
            sema::Symbol* s =
                call->callee ? ctx_.exprSymbol(*call->callee) : nullptr;
            if (declaredUserMethod(s))
                return rootIterator(*static_cast<const sema::MethodSymbol*>(s));
            const auto* ma =
                dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
            if (ma && isElementPreservingPassThrough(ma->member))
                return traceRoot(ma->target.get(), depth + 1);
            return nullptr;
        }
        if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(e)) {
            sema::Symbol* s = ctx_.exprSymbol(*id);
            auto* local = dynamic_cast<const sema::LocalSymbol*>(s);
            if (!local || reassigned_.count(local)) return nullptr;
            if (auto* ld = dynamic_cast<const ast::LocalDecl*>(local->decl))
                return traceRoot(ld->initializer.get(), depth + 1);
            // A §21.1 `const` local binds once by construction; follow it
            // exactly as a never-reassigned `var`.
            if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(local->decl))
                return traceRoot(lc->value.get(), depth + 1);
            // §29.11's second pass-through node: an `IGrouping` bound as the
            // iteration variable of a `for` over a `GroupBy(...)` call. Keyed
            // on the operator, never on the variable's type.
            if (auto* fs = dynamic_cast<const ast::ForStmt*>(local->decl)) {
                const auto* gb =
                    dynamic_cast<const ast::CallExpr*>(fs->iterable.get());
                const auto* gma =
                    gb ? dynamic_cast<const ast::MemberAccessExpr*>(
                             gb->callee.get())
                       : nullptr;
                if (gma && gma->member == "GroupBy" &&
                    !declaredUserMethod(ctx_.exprSymbol(*gb->callee)))
                    return traceRoot(gma->target.get(), depth + 1);
            }
            return nullptr;
        }
        return nullptr;
    }

    // `ms` is a ROOT when it is a same-unit iterator method reached by a
    // DIRECT call (not virtual dispatch, not an interface member) whose
    // declared return is the borrowing `IEnumerable<T>` at a class or
    // interface `T`.
    // The iterator's BODY, which the yield classification reads. An imported
    // method has no body here, and §29.11 keeps a cross-module iterator
    // silent ("Chosen, not forced": the artifact interface carries no
    // yield-classification fact), so the AST-only answer is the rule's own.
    static const ast::MethodDecl* iteratorBody(const sema::MethodSymbol& ms) {
        // SEAM-ACCESSOR: §29.11 classifies the same-unit iterator's yield sites, which exist only in its body; an imported iterator is a chosen silent root, so a null decl must answer "no root"
        return dynamic_cast<const ast::MethodDecl*>(ms.decl);
    }

    const sema::MethodSymbol* rootIterator(const sema::MethodSymbol& ms) {
        // §29.11's cross-module silent row (chosen, not forced).
        if (ms.parent && ctx_.isImported(ms.parent)) return nullptr;
        const ast::MethodDecl* md = iteratorBody(ms);
        if (!md || md->bodyKind != ast::MethodBodyKind::Block) return nullptr;
        // §29.11's indirectly-called silent row: virtual dispatch.
        if (ms.parent && ms.parent->kind == ast::TypeDeclKind::Interface)
            return nullptr;
        if (hasModifier(ms.modifiers, "virtual") ||
            hasModifier(ms.modifiers, "abstract") ||
            hasModifier(ms.modifiers, "override"))
            return nullptr;
        const sema::TypeRef* rt = sema::methodReturnResolvedType(ms, ctx_);
        if (!rt || rt->kind != sema::TypeRef::Kind::Named ||
            rt->headName() != "IEnumerable" || rt->genericArgs.size() != 1)
            return nullptr;
        if (!isClassOrInterfaceElement(rt->genericArgs[0])) return nullptr;
        if (!hasYieldReturn(*md)) return nullptr;
        return &ms;
    }

    static bool hasYieldReturn(const ast::MethodDecl& md) {
        bool found = false;
        for (const auto& s : md.stmts)
            if (s)
                forEachNestedStmt(*s, [&](const ast::Stmt& st) {
                    if (auto* ys = dynamic_cast<const ast::YieldStmt*>(&st))
                        if (!ys->isBreak && ys->value) found = true;
                });
        return found;
    }

    YieldSummary summary(const ast::MethodDecl& md) {
        auto it = summaries_.find(&md);
        if (it != summaries_.end()) return it->second;
        bool anyOwned = false, anyBorrow = false;
        for (const auto& s : md.stmts)
            if (s)
                forEachNestedStmt(*s, [&](const ast::Stmt& st) {
                    auto* ys = dynamic_cast<const ast::YieldStmt*>(&st);
                    if (!ys || ys->isBreak || !ys->value) return;
                    if (isEnumeratorOwnedYield(ys->value.get()))
                        anyOwned = true;
                    else
                        anyBorrow = true;
                });
        const YieldSummary r = !anyOwned  ? YieldSummary::NoEnumeratorOwned
                               : anyBorrow ? YieldSummary::Mixed
                                           : YieldSummary::AllEnumeratorOwned;
        summaries_.emplace(&md, r);
        return r;
    }

    bool isOwnedProduction(const ast::Expr* e) const {
        return e && (isMoveResult(e) ||
                     common::isFreshOwnedClassProducer(
                         e, ctx_, common::TypeParamResolver{}));
    }

    // §29.2 / §29.11: the minting arm (a fresh producer or a `move` result)
    // and the adopting arm (an unmarked read of a NAME the iterator's frame
    // owns).
    bool isEnumeratorOwnedYield(const ast::Expr* e) const {
        if (isOwnedProduction(e)) return true;
        const auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
        if (!id) return false;
        sema::Symbol* s = ctx_.exprSymbol(*id);
        if (auto* p = dynamic_cast<const sema::ParameterSymbol*>(s))
            return p->modifier == "owned";
        if (auto* l = dynamic_cast<const sema::LocalSymbol*>(s)) {
            if (auto* ld = dynamic_cast<const ast::LocalDecl*>(l->decl))
                return isOwnedProduction(ld->initializer.get());
            // A §21.1 `const` local adopts under the same test as a `var`.
            if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(l->decl))
                return isOwnedProduction(lc->value.get());
        }
        return false;
    }
};

}  // namespace

void checkTerminalAccessorProvenance(const ast::SourceFile& src,
                                     sema::SemaContext& ctx) {
    Pass(ctx).run(src);
}

}  // namespace bezel::ownership
