// What a captured variable and a closure borrow, for the consume-site freeze
// (§27.5, §39.1 provenance clause 1, §39.2, v0.388).
//
// The freeze of `checkConsumeFreeze` reads each holder's sources off tables that
// are keyed by text offsets: a store counts from where it is written until the
// next store to the same local. Three rules of the spec do not fit those tables:
//
//   * "A captured variable therefore has one source set at every read, inside or
//     outside the lambda: the union over every assignment to it, in the declaring
//     body or in any lambda body" (§27.5). A store that a lambda body makes has no
//     place in the declaring body's text, and the lambda's own locals have their
//     own flow.
//   * "It holds, for this count and wherever else its source set is read, every
//     value it is ever assigned" (§39.1 provenance clause 1): a closure counts for
//     what its captured variable holds when the closure is USED, not for what the
//     variable held where the closure was formed, and no later store to a
//     captured variable ends an earlier one.
//   * "a lambda's captures include the free bindings of every lambda nested in
//     its body", and a free binding is one wherever the body names it: in a
//     `case`, a `with`, an interpolated string, a literal, a range, a binding
//     atom.
//
// This file is a forward dataflow over one method body that decides exactly those
// cases and nothing else. It runs after the main pass, only over a body that has a
// lambda and a consume site, and it only ever ADDS the freeze error.
//
// THE STATE, per program point:
//   held[v]  what local or parameter `v` may borrow: `Own(x)`, a borrow of the
//            value owned binding `x` holds now; `Sent(x, c)`, a borrow of a value
//            of `x` that consume site `c` ended; `Var(w)`, whatever captured
//            binding `w` holds (read when `v` is used, so that an alias, a pin or
//            a closure "takes the whole union, whatever the order of the
//            assignments", §27.5).
//   dead[x]  the consume sites of owned `x` that no reassignment has followed.
//
// THE RULES:
//   * A binding that no lambda captures "contributes the assignments that reach
//     the read" (§39.1): an assignment replaces its set. That holds inside a
//     lambda body for the lambda's own locals too.
//   * A captured binding only gains: each assignment in its declaring body adds
//     to its set, and when a lambda is FORMED every store its body makes to the
//     binding (the stores of the lambdas nested in it included) is added, since
//     "the analysis follows no invocation" (§39.1). A declaration binds a fresh
//     variable (§27.5), so it starts the set again.
//   * A store that cannot have run before a consume adds nothing to it: the
//     freeze is of "a live local borrow of its current value" (§39.2), and the
//     value such a store borrows is the binding's next one.
//   * A closure holds `Var` of each free binding of its lambda. For an owned
//     binding that is the binding's own life: "a reassignment between the kill and
//     the invocation lifts it" (§39.3).
//   * At a consume site `c` of `x` every `Own(x)` becomes `Sent(x, c)`. A later
//     read of a binding that reaches a `Sent(x, c)` THROUGH A CAPTURED BINDING OR A
//     CLOSURE is the error, reported at `c`. A `Sent` that an uncaptured local
//     holds directly is the main pass's to decide, and is left to it.
//
// A lambda body is walked once, as a body of its own: its own locals and the
// consume sites in it are checked by the same rules, and what it stores to the
// bindings declared outside it is its summary.
//
// WHAT GIVES A BINDING A SOURCE. Only the producers below, whose borrow the text
// states (`sourceAtoms`), and only where the value is of a type that is proven to
// carry a borrow (`carries`, asked of every value and of every binding, and of
// the receiver and each argument of a call: "The receiver is counted as an
// argument of its type", §39.1). What a producer reads a part out of (the base
// of a member read, an indexed target, a scrutinee, the source of a `with`, the
// receiver of item 9) is read for what it holds, whatever its own type. Every
// other expression and every other type contributes nothing, so that the main
// pass's verdict stands for it.
//
//   The producers:
//    1. a read of a local or a parameter (§36.4: "source: same as `x`'s
//       source"), `move` of one included, through `as`, `!` and parentheses;
//    2. a lambda literal: its free bindings (§39.1 provenance clause 1);
//    3. `a ?? b`, a conditional, a `case` expression, a binding atom: the union
//       of the arms (§36.4);
//    4. a member read: a class or interface member of an object borrows the
//       object (§36.4, field and property rows), a component of a value that
//       holds borrows carries what the value does, a method reference its
//       receiver's source (§39.1 clause 2); a function value read from any
//       holder "carries the empty set" (clause 5, *Function-typed holders*);
//    5. an element read: of a collection, a borrow of the collection (§36.4,
//       indexer row); of an inline array or a span, what that carries;
//    6. a record construction, a choice case construction, a collection literal
//       that targets an inline array: what each operand carries (§9.7, §35.4,
//       §15.1.2); a `with`: what the new components carry, and what its source
//       carries where no replaced component can carry a borrow;
//    7. an invocation of a function value whose type does not return `owned`:
//       "the invoked value's set" (§39.1 clause 4), and for a result that is not
//       a function, what each plain argument carries (§36.5 row 4);
//    8. a call of a method declared in this compilation whose return is neither
//       `owned` nor a bare type parameter nor a function: the receiver (instance
//       and extension callee) or the plain arguments (static callee), §36.5
//       row 4, which rows 7 and 8 give a value that holds borrows;
//    9. a built-in member that the standard library declares a borrow of its
//       receiver's element (`common::isBuiltinBorrowReturningCall`), and one
//       whose result is a span of its receiver;
//   10. a `ref` or plain `out` location of a call with a declaration or of a
//       function value: the receiver and the plain and `ref` arguments (§39.1 *A
//       `ref` or plain `out` location outlives the call*); the variable of a
//       `for` over a local or member that is an inline array, a span or a
//       built-in collection of class elements (never an owning iteration,
//       §29.2); a pattern's binding, what the scrutinee carries. A location
//       among the arguments of a `new` or of an indexer is declared or stored
//       to as at a call, and is given nothing.
//
//   The types: a class or an interface, declared or built in; a function type; a
//   record, a choice or an inline array that holds a borrow at this instantiation
//   (`isBorrowBearingRecordOrSpan`, `isBorrowBearingChoiceHere`,
//   `isBorrowBearingInlineArray`), the four built-in span views included, where
//   every type it names is of a known kind.
//
//   NOT among them, so given nothing: a type parameter and a type that names one;
//   `Object`; a built-in value type (`DateTime`, `Guid`, `DictionaryEntry`, ...);
//   `string`; a `Task`-family type (§39.2 *Pending tasks* is not decided here: a
//   task's settlement is not followed); an inline array or a record of function
//   values. A heap collection is a class, so a binding of it borrows the
//   collection it was read from, and it is given nothing by its elements: "A heap
//   collection is no such holder, whether the borrow came into it by a store or
//   in a literal" (§39.2). A call that mints a frame or a task, a call of a
//   built-in or imported method outside item 9, a lazy query, an `await` and an
//   operator contribute nothing.
//
// A READ IN THE DECLARING BODY of a captured binding sees every value the
// binding was ever given, as a closure's read, an alias and a pin do (§27.5):
// a whole store that follows the consume ends no borrow that the binding held
// before it. A whole store to a binding that no lambda captures does. A pin is
// a `using var` whose initializer §37.4 lists as a borrow (`pinsBorrow`), read
// at the end of its scope; one of function type, or over a construction, is not.
//
// NOT DECIDED HERE (the main pass's verdict stands): an argument bound to a
// lambda's own parameter by a call of the closure (`f(x)`, no invocation is
// followed); a store through a field or a collection slot ("fields and collection
// slots are not frozen", §39.2); an explicit `Dispose()` or a discard as the kill
// (§39.3's use after disposal, not the freeze: only the consume sites that
// `checkConsumeFreeze` is asked about are read).

// THE VALUES OF A FUNCTION-TYPED BINDING. The same walk, run before the main pass
// (`traceFunctionValues`), records which values each read of a function-typed local
// or parameter may see: "at each read, the union of the sets ... over every
// assignment that reaches the read — a captured local or parameter over every
// assignment to it in any body" (§39.1 provenance clause 6). It follows no set and
// reports nothing; `forEachFunctionValue` hands the values to the sink checks.

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/OwnershipFacts.hpp"
#include "ownership/ExprWalker.hpp"
#include "ownership/Ownership_impl.hpp"
#include "sema/Sendability.hpp"

namespace bezel::ownership {

bool FunctionValueOrder::operator()(const ast::Expr* a, const ast::Expr* b) const {
    const auto at = [](const ast::Expr* e) {
        return e ? std::int64_t{e->span.begin.offset} : -1;
    };
    return std::pair(at(a), a) < std::pair(at(b), b);
}

class CapturedSets {
public:
    explicit CapturedSets(MethodOwnership& mo) : mo_(mo), ctx_(mo.ctx_) {}

    void run(const StmtList& body) {
        for (const auto& [offset, site] : mo_.consumeSites_)
            owners_.insert(site.consumed);
        scan(body);
        if (lambdas_.empty()) return;
        st_ = State{};
        walkBlock(body);
    }

    void traceFunctionValues(const StmtList& body) {
        tracing_ = true;
        scan(body);
        if (functionBindings_.empty()) return;
        st_ = State{};
        for (Sym s : functionBindings_)
            if (dynamic_cast<const sema::ParameterSymbol*>(s) && !declLambdaOf(s))
                startParameter(s);
        walkBlock(body);
    }

private:
    using Sym = const sema::Symbol*;

    struct Atom {
        enum Kind : std::uint8_t { Own, Sent, Var };
        Kind kind;
        Sym sym;
        std::uint32_t site;  // `Sent` only
        // Read out of a captured binding, where the variable that held it was
        // declared again (a closure of an earlier iteration keeps the last one).
        bool viaCapture = false;
        bool operator<(const Atom& o) const {
            return std::tie(kind, sym, site, viaCapture) <
                   std::tie(o.kind, o.sym, o.site, o.viaCapture);
        }
        bool operator==(const Atom& o) const {
            return kind == o.kind && sym == o.sym && site == o.site &&
                   viaCapture == o.viaCapture;
        }
    };
    using Atoms = std::set<Atom>;

    struct State {
        bool live = true;
        std::map<Sym, Atoms> held;
        std::map<Sym, std::set<std::uint32_t>> dead;
        // What an uncaptured function-typed binding may hold (tracing only).
        std::map<Sym, FunctionValues> values;
        bool operator==(const State& o) const {
            return live == o.live && held == o.held && dead == o.dead &&
                   values == o.values;
        }
    };

    // What forming a lambda does to the bindings declared outside it.
    struct Summary {
        std::map<Sym, Atoms> stores;
    };

    struct Loop {
        State brk;
        State cont;
    };

    MethodOwnership& mo_;
    sema::SemaContext& ctx_;

    // ---- the syntactic facts of the body --------------------------------
    std::vector<const ast::LambdaExpr*> lambdas_;
    std::unordered_map<Sym, const ast::LambdaExpr*> lambdaParamOf_;
    std::unordered_map<Sym, const ast::LambdaExpr*> declLambda_;
    std::unordered_map<const ast::LambdaExpr*, std::set<Sym>> freeVars_;
    std::set<Sym> captured_;
    std::unordered_map<const ast::Node*, std::vector<Sym>> declSyms_;
    std::set<Sym> owners_;
    // The type a binding is read at, where its symbol records none; null where
    // two reads disagree.
    std::unordered_map<Sym, const sema::TypeRef*> readType_;
    std::unordered_map<Sym, bool> carries_;

    // ---- the walk -------------------------------------------------------
    State st_;
    const ast::LambdaExpr* walkLambda_ = nullptr;  // null: the declaring body
    Summary* walkSummary_ = nullptr;
    std::map<Sym, Atoms> ever_;  // a lambda walk: all a captured local of it held
    bool silent_ = false;
    bool tracing_ = false;
    std::set<Sym> functionBindings_;  // those that the body names (tracing only)
    std::vector<Loop> loops_;
    std::vector<State> throwAccs_;
    std::vector<Sym> pins_;
    std::map<const ast::LambdaExpr*, Summary> summaries_;
    std::set<std::uint32_t> reported_;

    // ===================== syntactic scan ================================

    static bool tracked(Sym s) {
        return dynamic_cast<const sema::LocalSymbol*>(s) ||
               dynamic_cast<const sema::ParameterSymbol*>(s);
    }

    static bool inside(const ast::LambdaExpr& lam, std::uint32_t offset) {
        return offset >= lam.span.begin.offset && offset < lam.span.end.offset;
    }

    // The innermost lambda whose text holds `offset`; null in the declaring body.
    const ast::LambdaExpr* lambdaAt(std::uint32_t offset) const {
        const ast::LambdaExpr* best = nullptr;
        for (const ast::LambdaExpr* lam : lambdas_)
            if (inside(*lam, offset) &&
                (!best || lam->span.begin.offset >= best->span.begin.offset))
                best = lam;
        return best;
    }

    const ast::LambdaExpr* parentOf(const ast::LambdaExpr* lam) const {
        const ast::LambdaExpr* best = nullptr;
        for (const ast::LambdaExpr* other : lambdas_)
            if (other != lam && inside(*other, lam->span.begin.offset) &&
                other->span.end.offset >= lam->span.end.offset &&
                (!best || other->span.begin.offset >= best->span.begin.offset))
                best = other;
        return best;
    }

    // The lambda whose body declares `s`; null for a binding of the method body.
    const ast::LambdaExpr* declLambdaOf(Sym s) {
        const auto known = declLambda_.find(s);
        if (known != declLambda_.end()) return known->second;
        const ast::LambdaExpr* at = nullptr;
        if (const auto param = lambdaParamOf_.find(s); param != lambdaParamOf_.end())
            at = param->second;
        else if (mo_.methodParamSet_.count(const_cast<sema::Symbol*>(s)))
            at = nullptr;
        else if (s->decl)
            at = lambdaAt(s->decl->span.begin.offset);
        else
            at = lambdaAt(s->declLoc.offset);
        declLambda_[s] = at;
        return at;
    }

    void scan(const StmtList& body) {
        std::vector<const ast::IdentifierExpr*> names;
        auto onExpr = [&](const ast::Expr& e) {
            if (const auto* lam = dynamic_cast<const ast::LambdaExpr*>(&e)) {
                lambdas_.push_back(lam);
                if (const auto* params = ctx_.lambdaParams(lam))
                    for (sema::Symbol* p : *params)
                        if (p) lambdaParamOf_[p] = lam;
            } else if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e)) {
                names.push_back(id);
            }
        };
        auto onStmt = [](const ast::Stmt&) {};
        for (const auto& s : body)
            if (s) walkStmtDeep(*s, onExpr, onStmt);
        if (lambdas_.empty() && !tracing_) return;
        std::unordered_map<const ast::LambdaExpr*, const ast::LambdaExpr*> parent;
        for (const ast::LambdaExpr* lam : lambdas_) parent[lam] = parentOf(lam);
        for (const ast::IdentifierExpr* id : names) {
            Sym s = ctx_.exprSymbol(*id);
            if (!s || !tracked(s)) continue;
            if (tracing_) {
                if (!isFunctionBinding(s)) continue;
                functionBindings_.insert(s);
            }
            if (const sema::TypeRef* t = ctx_.exprType(*id)) {
                const auto [known, fresh] = readType_.emplace(s, t);
                if (!fresh && known->second &&
                    (known->second->kind != t->kind ||
                     known->second->declaration != t->declaration ||
                     known->second->primitive != t->primitive))
                    known->second = nullptr;
            }
            if (s->decl) {
                auto& syms = declSyms_[s->decl];
                if (std::find(syms.begin(), syms.end(), s) == syms.end())
                    syms.push_back(s);
            }
            const ast::LambdaExpr* declared = declLambdaOf(s);
            // A free binding of every lambda between the use and the declaration.
            for (const ast::LambdaExpr* lam = lambdaAt(id->span.begin.offset);
                 lam && lam != declared; lam = parent[lam]) {
                freeVars_[lam].insert(s);
                captured_.insert(s);
            }
        }
    }

    // ===================== state helpers =================================

    static void join(State& into, const State& from) {
        if (!from.live) return;
        if (!into.live) {
            into = from;
            return;
        }
        for (const auto& [s, atoms] : from.held)
            into.held[s].insert(atoms.begin(), atoms.end());
        for (const auto& [s, sites] : from.dead)
            into.dead[s].insert(sites.begin(), sites.end());
        for (const auto& [s, values] : from.values)
            into.values[s].insert(values.begin(), values.end());
    }

    static State deadState() {
        State s;
        s.live = false;
        return s;
    }

    // ===================== function values ===============================

    bool isFunctionBinding(Sym s) const {
        return mo_.isFunctionTypedLocal(const_cast<sema::Symbol*>(s)) ||
               isFunction(typeOf(s));
    }

    // A parameter holds what the caller passes: the null value.
    void startParameter(Sym s) { give(s, nullptr, true); }

    // `s` is given `value`; an empty one (`none`) is capture-free, as what an `out`
    // location receives and what is read out of a holder are (§39.1).
    void give(Sym s, const ast::Expr* value, bool replaces, bool none = false) {
        if (!tracing_ || !isFunctionBinding(s)) return;
        if (!none) mo_.functionValuesEver_[s].insert(value);
        if (isCaptured(s) || !localHere(s)) return;
        FunctionValues& held = st_.values[s];
        if (replaces) held.clear();
        if (!none) held.insert(value);
    }

    void traceRead(const ast::IdentifierExpr& id, Sym s) {
        if (const auto held = st_.values.find(s); held != st_.values.end())
            mo_.functionValuesAt_[&id].insert(held->second.begin(),
                                              held->second.end());
    }

    bool localHere(Sym s) { return declLambdaOf(s) == walkLambda_; }
    bool isOwner(Sym s) const { return owners_.count(s) != 0; }
    bool isCaptured(Sym s) const { return captured_.count(s) != 0; }

    // A point an exception may leave from: what a `catch` or a `finally` starts with.
    void noteThrowPoint() {
        if (!st_.live) return;
        for (State& acc : throwAccs_) join(acc, st_);
    }

    // What a read of `r` carries into the value that is built from it.
    Atoms atomsOfRead(Sym r) {
        Atoms out;
        if (!r || !tracked(r)) return out;
        if (isOwner(r)) out.insert(Atom{Atom::Own, r, 0});
        if (!localHere(r)) {
            if (!isOwner(r)) out.insert(Atom{Atom::Var, r, 0});
            return out;
        }
        if (isCaptured(r) && !isOwner(r)) {
            out.insert(Atom{Atom::Var, r, 0});
        } else if (const auto it = st_.held.find(r); it != st_.held.end()) {
            out.insert(it->second.begin(), it->second.end());
        }
        return out;
    }

    static bool isClassLike(const sema::TypeRef* t) {
        if (!t || t->kind != sema::TypeRef::Kind::Named) return false;
        if (!t->declaration)
            return sema::isDeclarationlessBuiltinClassType(t) ||
                   common::isBorrowBearingBuiltinClassRef(t);
        return !t->declaration->isValueBuiltin &&
               (t->declaration->kind == ast::TypeDeclKind::Class ||
                t->declaration->kind == ast::TypeDeclKind::Interface);
    }

    // ===================== what a type can carry ==========================

    using Kind = sema::TypeRef::Kind;

    const sema::TypeRef* typeOf(Sym s) const {
        if (const auto* local = dynamic_cast<const sema::LocalSymbol*>(s);
            local && local->declType)
            return local->declType;
        if (const auto* param = dynamic_cast<const sema::ParameterSymbol*>(s)) {
            if (param->resolvedDeclType) return param->resolvedDeclType;
            if (param->declType)
                if (const sema::TypeRef* t = ctx_.resolvedType(*param->declType))
                    return t;
        }
        const auto read = readType_.find(s);
        return read == readType_.end() ? nullptr : read->second;
    }

    static bool isFunction(const sema::TypeRef* t) {
        return t && t->kind == Kind::Function;
    }
    static bool isInlineArray(const sema::TypeRef* t) {
        return t && t->kind == Kind::InlineArray;
    }
    static std::string_view headOf(const sema::TypeRef* t) {
        if (!t || t->kind != Kind::Named) return {};
        return t->declaration ? t->declaration->name : t->headName();
    }
    static bool isTask(const sema::TypeRef* t) {
        return t && t->kind == Kind::Named && common::isTaskFamilyHead(headOf(t));
    }
    static bool isHeapCollection(const sema::TypeRef* t) {
        if (!t || t->kind != Kind::Named || t->declaration) return false;
        const std::string_view head = headOf(t);
        return common::isOwningCollectionHead(head) ||
               common::isPlainBuiltinCollectionHead(head);
    }

    // Whether every type that `t` names is of a known kind: no type parameter,
    // and no built-in that nothing here classifies.
    static bool known(const sema::TypeRef* t, int depth = 0) {
        if (!t || depth > 8) return false;
        switch (t->kind) {
            case Kind::Primitive:
            case Kind::Unit:
            case Kind::Function:
                return true;
            case Kind::InlineArray:
                return known(t->arrayElement, depth + 1);
            case Kind::Named:
                break;
            default:
                return false;
        }
        if (t->isResolvedTypeParam()) return false;
        if (!t->declaration && !sema::isDeclarationlessBuiltinClassType(t) &&
            !common::isBorrowBearingBuiltinClassRef(t) && !sema::isStdlibValueType(t))
            return false;
        for (const sema::TypeRef* arg : t->genericArgs)
            if (!known(arg, depth + 1)) return false;
        return true;
    }

    // Whether a value of type `t` is PROVEN to be one that can carry a borrow.
    // The types are those of §39.1 *A `ref` or plain `out` location outlives
    // the call* (v0.388): "a class or interface type, a function type, or a
    // borrow-bearing record, choice or inline array", read after substitution.
    // A type parameter, a type that names one, a built-in of unknown kind, a
    // built-in value type, `Object` and a `Task`-family type answer false: a
    // binding of such a type is given nothing ("A captured value that carries
    // no borrow ... contributes nothing", §39.1 provenance clause 1; a task is
    // read by §39.2 *Pending tasks*, which is not decided here).
    bool carries(const sema::TypeRef* t) const {
        if (!t) return false;
        if (t->kind == Kind::Function) return true;
        if (t->kind == Kind::InlineArray)
            return known(t) && mo_.isBorrowBearingInlineArray(t);
        if (t->kind != Kind::Named || t->isResolvedTypeParam() || isTask(t)) return false;
        if (isClassLike(t)) return true;
        return known(t) &&
               (mo_.isBorrowBearingRecordOrSpan(t) || mo_.isBorrowBearingChoiceHere(t));
    }

    // The one place where the type of a binding is read: `store` and `declare`
    // ask it for every value that any binding is given.
    bool bindingCarries(Sym s) {
        const auto cached = carries_.find(s);
        if (cached != carries_.end()) return cached->second;
        return carries_[s] = carries(typeOf(s));
    }

    // The function value that `e` invokes, with the arguments; null for any
    // other expression (a method call among them).
    const ast::Expr* invokedFunctionValue(
        const ast::Expr& e, const std::vector<ast::CallArgument>*& args) const {
        if (const auto* call = dynamic_cast<const ast::CallExpr*>(&e)) {
            if (!mo_.isFunctionValueCall(*call)) return nullptr;
            args = &call->args;
            return call->callee.get();
        }
        if (const auto* call = dynamic_cast<const ast::NullCondCallExpr*>(&e);
            call && call->callee && isFunction(ctx_.exprType(*call->callee)) &&
            !dynamic_cast<const sema::MethodSymbol*>(ctx_.exprSymbol(*call->callee))) {
            args = &call->args;
            return call->callee.get();
        }
        return nullptr;
    }

    // The modifier of the parameter that argument `i` is bound to, as the callee
    // declares it: its declaration, or the type of the function value called.
    std::string_view formalModifier(const ast::Expr* callee,
                                    const std::vector<ast::CallArgument>& args,
                                    std::size_t i, const CalleeFormals& formals) const {
        if (formals.valid()) {
            const std::size_t j = boundParamIndex(args, i, formals);
            return j < formals.size() ? formals.modifier(j) : std::string_view{};
        }
        const sema::TypeRef* fn = callee ? ctx_.exprType(*callee) : nullptr;
        if (isFunction(fn) && i < fn->funcParams.size())
            return fn->funcParams[i].modifier;
        return {};
    }

    Atoms closureAtoms(const ast::LambdaExpr& lam) {
        Atoms out;
        if (const auto it = freeVars_.find(&lam); it != freeVars_.end())
            for (Sym s : it->second) out.insert(Atom{Atom::Var, s, 0});
        return out;
    }

    // ===================== what a value borrows ===========================
    //
    // A value is given a set by the PRODUCERS listed in `sourceAtoms` and by no
    // other expression, and only where its own type is proven to carry a borrow.

    // `target` is the type of the place that the value is given to, where the
    // text names one: a collection literal has the type of its target (§36.4).
    Atoms valueAtoms(const ast::Expr& e, const sema::TypeRef* target = nullptr) {
        if (tracing_) return {};
        const sema::TypeRef* type = typeAt(e, target);
        return carries(type) ? sourceAtoms(e, type) : Atoms{};
    }

    const sema::TypeRef* typeAt(const ast::Expr& e, const sema::TypeRef* target) const {
        if (target && dynamic_cast<const ast::CollectionLiteralExpr*>(
                          MethodOwnership::peelTopCastBang(&e)))
            return target;
        const sema::TypeRef* type = ctx_.exprType(e);
        return type ? type : target;
    }

    // The object or value that a member, an element or a payload is read from.
    // A member of a type (static storage, a case of a choice) has none.
    const ast::Expr* readBase(const ast::Expr& e) const {
        const ast::Expr* base = nullptr;
        if (const auto* m = dynamic_cast<const ast::MemberAccessExpr*>(&e))
            base = m->target.get();
        else if (const auto* m = dynamic_cast<const ast::NullCondMemberExpr*>(&e))
            base = m->target.get();
        if (!base || dynamic_cast<const sema::TypeSymbol*>(ctx_.exprSymbol(*base)))
            return nullptr;
        return base;
    }

    // What the value of `e0` borrows, read after `e0` has been evaluated, with
    // no question asked of the type of `e0` itself (a base that a member is read
    // from need not carry a borrow: an owning choice, an owning inline array).
    Atoms sourceAtoms(const ast::Expr& e0, const sema::TypeRef* target = nullptr) {
        if (tracing_) return {};
        Atoms out;
        const ast::Expr* e = MethodOwnership::peelTopCastBang(&e0);
        if (!e) return out;
        const auto add = [&](const ast::Expr* part) {
            if (!part) return;
            const Atoms more = valueAtoms(*part);
            out.insert(more.begin(), more.end());
        };
        const auto addSource = [&](const ast::Expr* part) {
            if (!part) return;
            const Atoms more = sourceAtoms(*part);
            out.insert(more.begin(), more.end());
        };
        const sema::TypeRef* type = typeAt(*e, target);

        // 1. A read of a local or a parameter: "Borrowed (source: same as
        //    `x`'s source)", and for an owned one the binding itself (§36.4).
        if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(e)) {
            Sym s = ctx_.exprSymbol(*id);
            return s && tracked(s) ? atomsOfRead(s) : out;
        }
        // 2. A lambda literal: its free bindings (§39.1 provenance clause 1).
        if (const auto* lam = dynamic_cast<const ast::LambdaExpr*>(e))
            return closureAtoms(*lam);
        // 3. A join carries the union of its arms (§36.4's `??`, `if` and
        //    `case` rows), and a binding atom what its body does.
        if (const auto* be = dynamic_cast<const ast::BinaryExpr*>(e)) {
            if (be->op != "??") return out;
            addSource(be->left.get());
            addSource(be->right.get());
            return out;
        }
        if (const auto* c = dynamic_cast<const ast::ConditionalExpr*>(e)) {
            addSource(c->thenValue.get());
            addSource(c->elseValue.get());
            return out;
        }
        if (const auto* cx = dynamic_cast<const ast::CaseExpr*>(e)) {
            for (const ast::CaseArm& arm : cx->arms)
                if (arm.bodyKind == ast::CaseArmBodyKind::Expression)
                    addSource(arm.exprBody.get());
            return out;
        }
        if (const auto* atom = dynamic_cast<const ast::BindExpr*>(e)) {
            addSource(atom->body.get());
            return out;
        }
        // 4. A moved binding's value is the value itself, with what it carries.
        if (const auto* moved = dynamic_cast<const ast::UnaryExpr*>(e)) {
            if (moved->op != "move" || !moved->operand) return out;
            const auto* id =
                dynamic_cast<const ast::IdentifierExpr*>(moved->operand.get());
            if (!id) return out;
            Sym s = ctx_.exprSymbol(*id);
            if (!s || !tracked(s)) return out;
            out = atomsOfRead(s);
            for (const bool viaCapture : {false, true})
                out.erase(Atom{Atom::Own, s, 0, viaCapture});
            return out;
        }
        // 5. A member read. Of an object: "Field access `obj.f` ... Borrowed
        //    (source: `obj`)", the same for a property (§36.4), where the
        //    member is of a class or interface type; a value read out of an
        //    object's field is in the null-source form (§39.1 *Properties and
        //    static fields*). Of a value that holds borrows: the borrows it
        //    carries. "A function value read from a field, a collection, a
        //    property or an indexer carries the empty set" (clause 5), a
        //    component and a slot included (*Function-typed holders*); "a method
        //    reference contributes its bound receiver's source" (clause 2).
        if (dynamic_cast<const ast::MemberAccessExpr*>(e) ||
            dynamic_cast<const ast::NullCondMemberExpr*>(e)) {
            const ast::Expr* base = readBase(*e);
            if (!base) return out;
            if (isFunction(type)) {
                if (dynamic_cast<const sema::MethodSymbol*>(ctx_.exprSymbol(*e)))
                    addSource(base);
                return out;
            }
            if (isClassLike(ctx_.exprType(*base)) && !isClassLike(type)) return out;
            addSource(base);
            return out;
        }
        // 6. An element read: "Indexer access `coll[i]` ... Borrowed", the
        //    source the collection (§36.4); a slot of an inline array or of a
        //    span, what the array or the span carries. A value that holds
        //    borrows, read out of a heap collection, is given nothing: "A heap
        //    collection is no such holder" (§39.2). A range slice of an
        //    `Array<T>` is "Owned — a fresh `Array<T>`" (§36.4).
        if (const auto* ix = dynamic_cast<const ast::IndexExpr*>(e)) {
            if (!ix->target || isFunction(type)) return out;
            if (common::isBuiltinArrayRangeSliceIndex(*ix, ctx_)) return out;
            if (isClassLike(ctx_.exprType(*ix->target)) && !isClassLike(type)) return out;
            addSource(ix->target.get());
            return out;
        }
        // 7. A value built of parts carries what each part does: a record from
        //    its arguments (§9.7), a choice from its payloads (§35.4), an inline
        //    array from its elements (§15.1.2: "The inline array in
        //    `var ys: [1]Item := [x];` is a holder", §39.2). A `new` of a class
        //    and a literal of a heap collection are "Owned" (§36.4).
        if (const auto* made = dynamic_cast<const ast::NewExpr*>(e)) {
            if (!type || type->kind != Kind::Named || !type->declaration ||
                type->declaration->kind != ast::TypeDeclKind::Record)
                return out;
            for (const ast::CallArgument& arg : made->args)
                if (arg.modifier.empty()) add(arg.value.get());
            return out;
        }
        if (const auto* literal = dynamic_cast<const ast::CollectionLiteralExpr*>(e)) {
            if (literal->isDict || !isInlineArray(type) || type->arrayOwned) return out;
            for (const auto& element : literal->elements) add(element.get());
            return out;
        }
        //    A `with` copies its source and replaces the components it names.
        //    Where it replaces one that can carry a borrow, which borrows of the
        //    source remain is not read here, and the source contributes nothing.
        if (const auto* with = dynamic_cast<const ast::WithExpr*>(e)) {
            bool replacesBorrow = false;
            for (const auto& assign : with->assigns) {
                if (!assign.value) continue;
                replacesBorrow |= carries(ctx_.exprType(*assign.value));
                add(assign.value.get());
            }
            if (!replacesBorrow) addSource(with->source.get());
            return out;
        }
        // 8. A call (§36.5, v0.388).
        const std::vector<ast::CallArgument>* args = nullptr;
        const ast::Expr* callee = nullptr;
        if (const auto* call = dynamic_cast<const ast::CallExpr*>(e)) {
            callee = call->callee.get();
            args = &call->args;
        } else if (const auto* call = dynamic_cast<const ast::NullCondCallExpr*>(e)) {
            callee = call->callee.get();
            args = &call->args;
        }
        if (!callee) return out;
        const auto* plainCall = dynamic_cast<const ast::CallExpr*>(e);
        //    A case construction (row 8 reads it as its payloads).
        if (dynamic_cast<const sema::ChoiceCaseSymbol*>(ctx_.exprSymbol(*callee))) {
            const CalleeFormals formals = mo_.calleeOrChainFormals(callee, *args);
            for (std::size_t i = 0; i < args->size(); ++i)
                if ((*args)[i].modifier.empty() &&
                    formalModifier(callee, *args, i, formals) != "owned")
                    add((*args)[i].value.get());
            return out;
        }
        //    Row 1, "Owned", and rows 2 and 3, a task or a frame that the call
        //    mints: not a borrow of this body's reading (§39.2 *Pending tasks*
        //    and *Frame locals* are not decided here).
        if (common::producesFreshOwnedValue(*e, ctx_) || isTask(type) ||
            mo_.isFrameValue(*e))
            return out;
        const std::vector<ast::CallArgument>* fnArgs = nullptr;
        if (const ast::Expr* fn = invokedFunctionValue(*e, fnArgs)) {
            //    A function-value invocation. "Invoking a function value yields
            //    a value carrying the invoked value's set" (§39.1 clause 4);
            //    row 4, "Borrow, sources = the function value's source set ∪
            //    the sources every plain (non-`owned`) argument contributes",
            //    which rows 7 and 8 give a value that holds borrows.
            const sema::TypeRef* fnType = ctx_.exprType(*fn);
            if (!fnType || fnType->funcReturnOwned) return out;
            addSource(fn);
            if (isFunction(type)) return out;
            const CalleeFormals none;
            for (std::size_t i = 0; i < fnArgs->size(); ++i) {
                const std::string_view written = (*fnArgs)[i].modifier;
                const std::string_view formal = formalModifier(fn, *fnArgs, i, none);
                if ((written.empty() || written == "ref") && formal != "owned" &&
                    formal != "scoped")
                    add((*fnArgs)[i].value.get());
            }
            return out;
        }
        //    "a method's function-typed return is capture-free under the sink
        //    rule, so a method call's result carries the empty set" (clause 4).
        if (isFunction(type)) return out;
        const ast::Expr* receiver = readBase(*callee);
        const auto* method =
            dynamic_cast<const sema::MethodSymbol*>(ctx_.exprSymbol(*callee));
        const ast::MethodDecl* decl =
            plainCall ? common::calleeMethodDecl(*plainCall, ctx_) : nullptr;
        if (method && decl) {
            //    A declared method whose declaration is read here. Row 4: "a
            //    plain concrete class or interface type": instance and extension
            //    callee, "source = the receiver"; static callee, "sources = what
            //    each plain argument contributes"; rows 7 and 8 give a value
            //    that holds borrows the same sources. Row 5, a bare type
            //    parameter, is not decided here. The receiver is asked by its
            //    type, as an argument is: a "value-typed ... argument,
            //    contributes nothing" (§36.5 item 5).
            const sema::TypeRef* declared =
                decl->returnType ? ctx_.resolvedType(*decl->returnType) : nullptr;
            if (!declared || declared->isResolvedTypeParam() || decl->returnOwned ||
                common::calleeReturnsOwned(*method, ctx_))
                return out;
            const bool isStatic =
                std::find(decl->modifiers.begin(), decl->modifiers.end(), "static") !=
                decl->modifiers.end();
            if (method->extensionDecl) {
                if (receiver)
                    add(receiver);
                else if (!args->empty() && (*args)[0].modifier.empty())
                    add((*args)[0].value.get());
                return out;
            }
            if (!isStatic) {
                if (receiver) add(receiver);
                return out;
            }
            const CalleeFormals formals = mo_.calleeOrChainFormals(callee, *args);
            if (!formals.valid()) return out;
            for (std::size_t i = 0; i < args->size(); ++i)
                if ((*args)[i].modifier.empty() &&
                    formalModifier(callee, *args, i, formals).empty())
                    add((*args)[i].value.get());
            return out;
        }
        if (method || !receiver || !plainCall) return out;
        //    A built-in member whose result the standard library declares a
        //    borrow of the receiver's element, and one that gives a span of its
        //    receiver (row 7: "a value type that holds borrows carries the
        //    sources row 4 gives that kind").
        if (common::isBuiltinBorrowReturningCall(*plainCall, ctx_) ||
            common::isBuiltinSpanViewType(type))
            addSource(receiver);
        return out;
    }

    // Every consume site that `atoms` reaches through a captured binding.
    void resolveVar(Sym s, std::set<std::uint32_t>& sites, std::set<Sym>& seen) {
        if (!seen.insert(s).second) return;
        if (const auto d = st_.dead.find(s); d != st_.dead.end())
            sites.insert(d->second.begin(), d->second.end());
        if (const auto h = st_.held.find(s); h != st_.held.end())
            for (const Atom& a : h->second) {
                if (a.kind == Atom::Sent) sites.insert(a.site);
                if (a.kind == Atom::Var) resolveVar(a.sym, sites, seen);
            }
    }

    void reportSites(const std::set<std::uint32_t>& sites, const std::string& holder) {
        for (std::uint32_t at : sites) {
            const auto site = mo_.consumeSites_.find(at);
            if (site == mo_.consumeSites_.end()) continue;
            if (!reported_.insert(at).second) continue;
            // One freeze diagnostic per consume site.
            if (mo_.refusedAt(site->second.loc, "cannot consume")) continue;
            mo_.reportOnce(
                Severity::Error, site->second.loc,
                std::string("cannot consume `") + std::string(site->second.consumed->name) +
                    "` here: the borrow held by " + holder +
                    " is still live \xe2\x80\x94 a captured variable holds every value "
                    "it is ever assigned, in the declaring body or in a lambda body, "
                    "and a closure holds what it captures, so the later use would "
                    "read freed memory (consume-site freeze, "
                    "\xc2\xa7""27.5, \xc2\xa7""39.1, \xc2\xa7""39.2, v0.388)");
        }
    }

    // A read of `s`: an error where it reaches, through a captured binding or a
    // closure, a borrow that a consume site has ended.
    void checkUse(Sym s, const ast::Expr* typedAs) {
        if (silent_ || !st_.live) return;
        if (typedAs && mo_.argHoldsNoBorrow(*typedAs)) return;
        const auto h = st_.held.find(s);
        if (h == st_.held.end()) return;
        std::set<std::uint32_t> sites;
        std::set<Sym> seen{s};
        for (const Atom& a : h->second) {
            if (a.kind == Atom::Sent && (isCaptured(s) || a.viaCapture))
                sites.insert(a.site);
            if (a.kind == Atom::Var) resolveVar(a.sym, sites, seen);
        }
        if (!sites.empty())
            reportSites(sites, "`" + std::string(s->name) + "`");
    }

    void checkClosureUse(const ast::LambdaExpr& lam) {
        if (silent_ || !st_.live) return;
        std::set<std::uint32_t> sites;
        std::set<Sym> seen;
        if (const auto it = freeVars_.find(&lam); it != freeVars_.end())
            for (Sym s : it->second) resolveVar(s, sites, seen);
        if (!sites.empty()) reportSites(sites, "the closure formed afterwards");
    }

    // ===================== stores ========================================

    void store(Sym target, const Atoms& given, bool replaces,
               const ast::Expr* value = nullptr) {
        if (!target || !tracked(target) || !st_.live) return;
        give(target, value, replaces, !value);
        const Atoms none;
        const Atoms& atoms = bindingCarries(target) ? given : none;
        if (!localHere(target)) {
            // A lambda body's store to a binding declared outside it.
            if (walkSummary_ && !atoms.empty())
                walkSummary_->stores[target].insert(atoms.begin(), atoms.end());
            return;
        }
        if (isCaptured(target)) {
            // It only gains: "every value it is ever assigned" (§39.1
            // provenance clause 1), so a whole store ends nothing here.
            if (atoms.empty()) return;
            st_.held[target].insert(atoms.begin(), atoms.end());
            if (walkLambda_) ever_[target].insert(atoms.begin(), atoms.end());
            return;
        }
        if (replaces) {
            if (atoms.empty())
                st_.held.erase(target);
            else
                st_.held[target] = atoms;
        } else if (!atoms.empty()) {
            st_.held[target].insert(atoms.begin(), atoms.end());
        }
    }

    // A declaration binds a fresh variable (§27.5). What still names the last
    // one (a closure of an earlier iteration) keeps what that one held.
    //
    // `fromHolder`: the binding is given a part of the value that `given` is the
    // set of (a payload bound out by a pattern, an element of what a `for`
    // walks). "A function value read from any holder carries the empty set"
    // (§39.1 *Function-typed holders*, v0.388).
    void declare(Sym target, const Atoms& given, bool fromHolder = false,
                 const ast::Expr* value = nullptr) {
        if (!target || !tracked(target) || !st_.live) return;
        give(target, value, true, !value || fromHolder);
        if (!localHere(target)) return;
        const Atoms none;
        const Atoms& atoms =
            !bindingCarries(target) || (fromHolder && isFunction(typeOf(target)))
                ? none
                : given;
        if ((isCaptured(target) || isOwner(target)) &&
            (st_.held.count(target) || st_.dead.count(target))) {
            Atoms last;
            std::set<Sym> seen;
            flatten(target, last, seen);
            for (auto& [holder, set] : st_.held) {
                if (holder == target) continue;
                if (set.erase(Atom{Atom::Var, target, 0}))
                    set.insert(last.begin(), last.end());
            }
        }
        st_.dead.erase(target);
        if (atoms.empty())
            st_.held.erase(target);
        else
            st_.held[target] = atoms;
        if (walkLambda_ && isCaptured(target))
            ever_[target].insert(atoms.begin(), atoms.end());
    }

    // What `Var(s)` stands for now, with no `Var` of a binding in `seen` left in it.
    void flatten(Sym s, Atoms& out, std::set<Sym>& seen) {
        if (!seen.insert(s).second) return;
        if (const auto d = st_.dead.find(s); d != st_.dead.end())
            for (std::uint32_t at : d->second)
                out.insert(Atom{Atom::Sent, s, at, true});
        if (const auto h = st_.held.find(s); h != st_.held.end())
            for (const Atom& a : h->second) {
                if (a.kind == Atom::Var)
                    flatten(a.sym, out, seen);
                else
                    out.insert(Atom{a.kind, a.sym, a.site, true});
            }
    }

    void consumeAt(std::uint32_t offset, Sym s) {
        if (!st_.live) return;
        const auto site = mo_.consumeSites_.find(offset);
        if (site == mo_.consumeSites_.end() || site->second.consumed != s) return;
        for (auto& [holder, set] : st_.held)
            for (const bool viaCapture : {false, true})
                if (set.erase(Atom{Atom::Own, s, 0, viaCapture}))
                    set.insert(Atom{Atom::Sent, s, offset, viaCapture});
        st_.dead[s].insert(offset);
        noteThrowPoint();
    }

    // ===================== lambdas =======================================

    const Summary& summarize(const ast::LambdaExpr& lam) {
        if (const auto done = summaries_.find(&lam); done != summaries_.end())
            return done->second;
        State savedState = std::move(st_);
        const ast::LambdaExpr* savedLambda = walkLambda_;
        Summary* savedSummary = walkSummary_;
        std::map<Sym, Atoms> savedEver = std::move(ever_);
        const bool savedSilent = silent_;
        std::vector<Loop> savedLoops = std::move(loops_);
        std::vector<State> savedAccs = std::move(throwAccs_);
        std::vector<Sym> savedPins = std::move(pins_);

        Summary raw;
        st_ = State{};
        walkLambda_ = &lam;
        walkSummary_ = &raw;
        ever_.clear();
        silent_ = false;  // a lambda body is checked as its own body, once
        loops_.clear();
        throwAccs_.clear();
        pins_.clear();
        if (const auto* params = tracing_ ? ctx_.lambdaParams(&lam) : nullptr)
            for (Sym p : *params)
                if (p) startParameter(p);
        if (lam.isBlockBody)
            walkBlock(lam.stmts);
        else if (lam.exprBody)
            eval(*lam.exprBody, false);

        // Only bindings declared outside the lambda are visible outside it: an
        // owned local of the body ends with the body, and a captured local of the
        // body stands for all it ever held.
        Summary out;
        const std::function<void(const Atoms&, Atoms&, std::set<Sym>&)> exported =
            [&](const Atoms& from, Atoms& into, std::set<Sym>& seen) {
                for (const Atom& a : from) {
                    const bool own = declLambdaOf(a.sym) == &lam ||
                                     insideLambda(lam, a.sym);
                    if (!own) {
                        into.insert(a);
                    } else if (a.kind == Atom::Var && seen.insert(a.sym).second) {
                        if (const auto e = ever_.find(a.sym); e != ever_.end())
                            exported(e->second, into, seen);
                    }
                }
            };
        for (const auto& [target, atoms] : raw.stores) {
            Atoms kept;
            std::set<Sym> seen;
            exported(atoms, kept, seen);
            if (!kept.empty()) out.stores[target] = std::move(kept);
        }

        st_ = std::move(savedState);
        walkLambda_ = savedLambda;
        walkSummary_ = savedSummary;
        ever_ = std::move(savedEver);
        silent_ = savedSilent;
        loops_ = std::move(savedLoops);
        throwAccs_ = std::move(savedAccs);
        pins_ = std::move(savedPins);
        return summaries_[&lam] = std::move(out);
    }

    // Whether `s` is declared in `lam`'s body or in a lambda nested in it.
    bool insideLambda(const ast::LambdaExpr& lam, Sym s) {
        for (const ast::LambdaExpr* at = declLambdaOf(s); at;) {
            if (at == &lam) return true;
            const ast::LambdaExpr* up = parentOf(at);
            if (up == at) break;
            at = up;
        }
        return false;
    }

    // Forming a lambda: "no assignment to a captured binding is ordered against a
    // closure's reads of it" (§39.1), so every store of its body counts from here.
    void form(const ast::LambdaExpr& lam, bool bound) {
        if (!st_.live) return;
        const Summary& sum = summarize(lam);
        for (const auto& [target, atoms] : sum.stores) store(target, atoms, false);
        // A closure that is not bound to a local is used where it stands.
        if (!bound) checkClosureUse(lam);
    }

    // ===================== expressions ===================================

    void readIdent(const ast::IdentifierExpr& id) {
        Sym s = ctx_.exprSymbol(id);
        if (!s || !tracked(s)) return;
        if (tracing_) return traceRead(id, s);
        checkUse(s, &id);
        consumeAt(id.span.begin.offset, s);
    }

    // `bound`: the value of `e` is what a local is given, so a lambda here is not
    // used where it stands.
    void eval(const ast::Expr& e, bool bound) {
        if (!st_.live) return;
        if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e)) {
            readIdent(*id);
            return;
        }
        if (const auto* lam = dynamic_cast<const ast::LambdaExpr*>(&e)) {
            form(*lam, bound);
            return;
        }
        if (const auto* mt = dynamic_cast<const ast::MarkedTransferExpr*>(&e)) {
            const auto site = mo_.consumeSites_.find(mt->span.begin.offset);
            if (site != mo_.consumeSites_.end())
                consumeAt(mt->span.begin.offset, site->second.consumed);
            return;
        }
        if (const auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(&e)) {
            if (pb->operand) eval(*pb->operand, bound);
            return;
        }
        if (const auto* tt = dynamic_cast<const ast::TypeTestExpr*>(&e)) {
            if (tt->operand) eval(*tt->operand, bound && tt->op == "as");
            return;
        }
        if (const auto* be = dynamic_cast<const ast::BinaryExpr*>(&e);
            be && (be->op == "and" || be->op == "or" || be->op == "??")) {
            if (be->left) eval(*be->left, bound && be->op == "??");
            State skipped = st_;
            if (be->right) eval(*be->right, bound && be->op == "??");
            join(st_, skipped);
            return;
        }
        if (const auto* c = dynamic_cast<const ast::ConditionalExpr*>(&e)) {
            if (c->condition) eval(*c->condition, false);
            State base = st_;
            if (c->thenValue) eval(*c->thenValue, bound);
            State after = std::move(st_);
            st_ = std::move(base);
            if (c->elseValue) eval(*c->elseValue, bound);
            join(st_, after);
            return;
        }
        if (const auto* cx = dynamic_cast<const ast::CaseExpr*>(&e)) {
            caseArms(cx->scrutinee.get(), cx->arms, bound);
            return;
        }
        if (const auto* atom = dynamic_cast<const ast::BindExpr*>(&e)) {
            for (const auto& clause : atom->clauses)
                if (clause) walkStmt(*clause);
            if (atom->body) eval(*atom->body, bound);
            return;
        }
        if (const auto* call = dynamic_cast<const ast::CallExpr*>(&e)) {
            evalCall(call->callee.get(), call->args);
            return;
        }
        if (const auto* call = dynamic_cast<const ast::NullCondCallExpr*>(&e)) {
            evalCall(call->callee.get(), call->args);
            return;
        }
        // The arguments of a `new` and of an indexer are a call's: an `out var`
        // among them is a declaration, so in a loop it "binds a fresh variable"
        // each time (§27.5).
        if (const auto* made = dynamic_cast<const ast::NewExpr*>(&e)) {
            evalCall(nullptr, made->args);
            return;
        }
        if (const auto* ix = dynamic_cast<const ast::IndexExpr*>(&e)) {
            if (ix->target) eval(*ix->target, false);
            evalCall(nullptr, ix->indices);
            return;
        }
        if (const auto* thrown = dynamic_cast<const ast::ThrowExpr*>(&e)) {
            if (thrown->operand) eval(*thrown->operand, false);
            noteThrowPoint();
            st_.live = false;
            return;
        }
        forEachChild(
            e, [&](const ast::Expr& c) { eval(c, false); },
            [&](const ast::Stmt& s) { walkStmt(s); });
    }

    // The local whose own storage `target` writes into (a slot of an inline
    // array, a member of a record), or null. What the target reads on the way is
    // evaluated.
    Sym storeRoot(const ast::Expr& target) {
        const ast::Expr* base = nullptr;
        if (const auto* m = dynamic_cast<const ast::MemberAccessExpr*>(&target)) {
            base = m->target.get();
        } else if (const auto* ix = dynamic_cast<const ast::IndexExpr*>(&target)) {
            base = ix->target.get();
            for (const ast::CallArgument& a : ix->indices)
                if (a.value) eval(*a.value, false);
        } else {
            eval(target, false);
            return nullptr;
        }
        if (!base) return nullptr;
        // A write through a reference reads the reference.
        const sema::TypeRef* type = ctx_.exprType(*base);
        if (!type || isClassLike(type)) {
            eval(*base, false);
            return nullptr;
        }
        if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(base)) {
            Sym s = ctx_.exprSymbol(*id);
            return s && tracked(s) ? s : nullptr;
        }
        return storeRoot(*base);
    }

    void evalCall(const ast::Expr* callee, const std::vector<ast::CallArgument>& args) {
        if (callee) eval(*callee, false);
        struct Location {
            Sym sym;
            std::size_t arg;
            bool whole;  // the binding itself, not a member or a slot of it
        };
        std::vector<Location> locations;
        for (std::size_t i = 0; i < args.size(); ++i) {
            const ast::CallArgument& arg = args[i];
            if (!arg.value) continue;
            const bool isRef = arg.modifier == "ref";
            const bool isOut = arg.modifier.substr(0, 3) == "out";
            if (!isRef && !isOut) {
                eval(*arg.value, false);
                continue;
            }
            if (const auto* id =
                    dynamic_cast<const ast::IdentifierExpr*>(arg.value.get())) {
                Sym s = ctx_.exprSymbol(*id);
                if (!s)
                    if (const auto d = declSyms_.find(id);
                        d != declSyms_.end() && !d->second.empty())
                        s = d->second.front();
                if (isRef) readIdent(*id);
                if (s && tracked(s)) locations.push_back({s, i, true});
                continue;
            }
            if (Sym root = storeRoot(*arg.value)) locations.push_back({root, i, false});
        }
        // The call runs the closure once its arguments are evaluated: "A local
        // closure that captures `x` carries `x`, so `f(move x)` is rejected"
        // (§39.2, v0.388).
        if (const auto* fn = dynamic_cast<const ast::IdentifierExpr*>(callee)) {
            Sym s = ctx_.exprSymbol(*fn);
            if (s && tracked(s)) checkUse(s, fn);
        }
        if (locations.empty() || !st_.live) return;
        // "A `ref` or plain `out` location outlives the call" (§39.1, v0.388):
        // "the sources the receiver and every plain (non-`owned`, non-`scoped`)
        // argument contribute ... and the current value of every such `ref`
        // argument". The modifier is the one the callee declares.
        // Only a call whose declaration is read gives a location anything: a
        // declared member, or a function value, whose type spells its slots.
        // A `new` and an indexer (no `callee`) are not read.
        const CalleeFormals formals =
            callee ? mo_.calleeOrChainFormals(callee, args) : CalleeFormals{};
        const bool functionValue =
            callee && isFunction(ctx_.exprType(*callee)) &&
            !dynamic_cast<const sema::MethodSymbol*>(ctx_.exprSymbol(*callee));
        const bool read = formals.valid() || functionValue;
        Atoms carried;
        // "The receiver is counted as an argument of its type" (§39.1), so one
        // of a type that carries no borrow contributes nothing.
        if (read && callee && !functionValue)
            if (const ast::Expr* receiver = readBase(*callee)) {
                const Atoms more = valueAtoms(*receiver);
                carried.insert(more.begin(), more.end());
            }
        // Where a function value is invoked, the receiver is the function value,
        // and it contributes its source set, as it does to the result (§39.1
        // provenance clause 4). The borrow reaches the location through the
        // closure, so it is this pass's to report, in an uncaptured local too.
        if (functionValue)
            for (Atom a : sourceAtoms(*callee)) {
                if (a.kind != Atom::Var) a.viaCapture = true;
                carried.insert(a);
            }
        for (std::size_t i = 0; read && i < args.size(); ++i) {
            const ast::CallArgument& arg = args[i];
            if (!arg.value || !(arg.modifier.empty() || arg.modifier == "ref")) continue;
            const std::string_view formal = formalModifier(callee, args, i, formals);
            if (formal == "owned" || formal == "scoped") continue;
            const Atoms more = valueAtoms(*arg.value);
            carried.insert(more.begin(), more.end());
        }
        const Atoms none;
        for (const Location& at : locations) {
            const ast::CallArgument& arg = args[at.arg];
            const sema::TypeRef* type = at.whole ? typeOf(at.sym) : nullptr;
            if (!type) type = ctx_.exprType(*arg.value);
            // A location of function type receives a capture-free value: "an
            // `out` location carries the empty set and a `ref` location the set
            // it carried before the call". An `out owned` one receives a value
            // of its own, and only a type that can carry a borrow is such a
            // location.
            const bool nothing =
                !read || isFunction(type) || !carries(type) ||
                arg.modifier.find("owned") != std::string_view::npos ||
                formalModifier(callee, args, at.arg, formals) == "out owned" ||
                mo_.builtinOutOwnedArg(callee, at.arg);
            const Atoms& given = nothing ? none : carried;
            if (arg.modifier == "ref" || !at.whole) {
                store(at.sym, given, false);
            } else if (arg.modifier == "out var" || arg.modifier == "out using var") {
                declare(at.sym, given);
            } else {
                if (localHere(at.sym)) st_.dead.erase(at.sym);
                store(at.sym, given, true);
            }
        }
    }

    // `part`: the pattern binds a payload or a component of the matched value.
    void bindPattern(const ast::Pattern& p, const Atoms& atoms, bool part = false,
                     const ast::Expr* matched = nullptr) {
        const auto bind = [&](const ast::Node* anchor, const ast::Pattern* pattern,
                              bool fromHolder) {
            std::vector<Sym> syms;
            if (pattern)
                if (Sym s = ctx_.patternSymbol(*pattern)) syms.push_back(s);
            if (const auto d = declSyms_.find(anchor); d != declSyms_.end())
                for (Sym s : d->second)
                    if (std::find(syms.begin(), syms.end(), s) == syms.end())
                        syms.push_back(s);
            for (Sym s : syms) declare(s, atoms, fromHolder, matched);
        };
        if (const auto* bp = dynamic_cast<const ast::BindingPattern*>(&p)) {
            bind(bp, bp, part);
        } else if (const auto* dp = dynamic_cast<const ast::DestructuringPattern*>(&p)) {
            for (const ast::PositionalPattern& sub : dp->subPatterns) {
                if (sub.pattern) bindPattern(*sub.pattern, atoms, true);
                if (sub.nakedAnchor)
                    bind(sub.nakedAnchor.get(), sub.nakedAnchor.get(), true);
            }
        } else if (const auto* alt = dynamic_cast<const ast::AltPattern*>(&p)) {
            for (const auto& member : alt->members)
                if (member) bindPattern(*member, atoms, part, matched);
        }
    }

    void caseArms(const ast::Expr* scrutinee, const std::vector<ast::CaseArm>& arms,
                  bool bound) {
        Atoms matched;
        if (scrutinee) {
            eval(*scrutinee, false);
            matched = sourceAtoms(*scrutinee);
        }
        if (arms.empty() || !st_.live) return;
        const State base = st_;
        State after = deadState();
        for (const ast::CaseArm& arm : arms) {
            st_ = base;
            if (arm.pattern) bindPattern(*arm.pattern, matched, false, scrutinee);
            if (arm.guard) eval(*arm.guard, false);
            if (arm.bodyKind == ast::CaseArmBodyKind::Expression) {
                if (arm.exprBody) eval(*arm.exprBody, bound);
            } else {
                walkBlock(arm.stmts);
            }
            join(after, st_);
        }
        st_ = std::move(after);
    }

    // What the variable of a `for` is given: an element of a built-in
    // collection that a local, a parameter or a member names is a borrow whose
    // source is the collection (§36.4's indexer row), an element of an inline
    // array or of a span what the array or the span carries. The variable of an
    // owning iteration owns its element (§29.2), and an element that a call's
    // frame yields is not decided here.
    Atoms elementAtoms(const ast::ForStmt& fs) {
        const ast::Expr* source = MethodOwnership::peelTopCastBang(fs.iterable.get());
        if (!source || common::iterableIsOwningEnumerable(fs, ctx_)) return {};
        if (!dynamic_cast<const ast::IdentifierExpr*>(source) &&
            !dynamic_cast<const ast::MemberAccessExpr*>(source))
            return {};
        const sema::TypeRef* type = ctx_.exprType(*source);
        const bool collection = isHeapCollection(type) &&
                                type->genericArgs.size() == 1 &&
                                isClassLike(type->genericArgs[0]);
        if (!isInlineArray(type) && !collection && !common::isBuiltinSpanViewType(type))
            return {};
        return sourceAtoms(*source);
    }

    // ===================== statements ====================================

    // Whether `using var y := e` is a borrow pin, live to the end of its scope
    // (§37.4 *`using var` initialized from a borrow*: "a method call without an
    // `owned` return", "an indexer access", "a field read", "an unmarked read of
    // a borrow-state named binding", and a meet with such an arm). A local of
    // function type is none: it "serves only the non-reassignability role"
    // (§37.8). A construction is not in that list, and is not pinned here.
    bool pinsBorrow(const ast::Expr* e0) const {
        const ast::Expr* e = e0 ? MethodOwnership::peelTopCastBang(e0) : nullptr;
        if (!e) return false;
        if (const auto* be = dynamic_cast<const ast::BinaryExpr*>(e))
            return be->op == "??" &&
                   (pinsBorrow(be->left.get()) || pinsBorrow(be->right.get()));
        if (const auto* c = dynamic_cast<const ast::ConditionalExpr*>(e))
            return pinsBorrow(c->thenValue.get()) || pinsBorrow(c->elseValue.get());
        if (const auto* cx = dynamic_cast<const ast::CaseExpr*>(e)) {
            for (const auto& arm : cx->arms)
                if (pinsBorrow(arm.exprBody.get())) return true;
            return false;
        }
        if (const auto* atom = dynamic_cast<const ast::BindExpr*>(e))
            return pinsBorrow(atom->body.get());
        // A choice case construction is spelt as a member read or a call.
        if (dynamic_cast<const sema::ChoiceCaseSymbol*>(ctx_.exprSymbol(*e)))
            return false;
        if (dynamic_cast<const ast::IdentifierExpr*>(e) ||
            dynamic_cast<const ast::MemberAccessExpr*>(e) ||
            dynamic_cast<const ast::NullCondMemberExpr*>(e) ||
            dynamic_cast<const ast::IndexExpr*>(e))
            return true;
        const ast::Expr* callee = nullptr;
        if (const auto* call = dynamic_cast<const ast::CallExpr*>(e))
            callee = call->callee.get();
        else if (const auto* cond = dynamic_cast<const ast::NullCondCallExpr*>(e))
            callee = cond->callee.get();
        return callee &&
               !dynamic_cast<const sema::ChoiceCaseSymbol*>(ctx_.exprSymbol(*callee));
    }

    void checkPins(std::size_t from) {
        for (std::size_t i = from; i < pins_.size(); ++i) checkUse(pins_[i], nullptr);
    }

    void walkBlock(const StmtList& stmts) {
        const std::size_t pinsBefore = pins_.size();
        for (const auto& s : stmts) {
            if (!st_.live) break;
            if (!s) continue;
            walkStmt(*s);
            noteThrowPoint();
        }
        // A pin is live to the end of its scope (§37.4).
        if (st_.live) checkPins(pinsBefore);
        pins_.resize(pinsBefore);
    }

    template <class OnePass>
    void loop(OnePass&& onePass) {
        if (!st_.live) return;
        State head = st_;
        const bool savedSilent = silent_;
        silent_ = true;
        for (int round = 0; round < 64; ++round) {
            State exit = deadState();
            st_ = head;
            onePass(exit);
            State next = head;
            join(next, st_);
            if (next == head) break;
            head = std::move(next);
        }
        silent_ = savedSilent;
        State exit = deadState();
        st_ = head;
        onePass(exit);
        st_ = std::move(exit);
    }

    // The body of one iteration; leaves `st_` at the back edge and adds the
    // `break` states to `exit`.
    void loopBody(const StmtList& body, State& exit) {
        loops_.push_back(Loop{deadState(), deadState()});
        walkBlock(body);
        Loop done = std::move(loops_.back());
        loops_.pop_back();
        join(st_, done.cont);
        join(exit, done.brk);
    }

    void walkStmt(const ast::Stmt& s) {
        if (!st_.live) return;
        if (const auto* ld = dynamic_cast<const ast::LocalDecl*>(&s)) {
            Atoms atoms;
            if (ld->initializer) {
                eval(*ld->initializer, true);
                const auto d = declSyms_.find(ld);
                if (st_.live)
                    atoms = valueAtoms(*ld->initializer,
                                       d != declSyms_.end() && d->second.size() == 1
                                           ? typeOf(d->second.front())
                                           : nullptr);
            }
            if (const auto d = declSyms_.find(ld); d != declSyms_.end())
                for (Sym sym : d->second) {
                    declare(sym, atoms, false, ld->initializer.get());
                    if (ld->isUsing && !isFunction(typeOf(sym)) &&
                        pinsBorrow(ld->initializer.get()))
                        pins_.push_back(sym);
                }
            return;
        }
        if (const auto* lc = dynamic_cast<const ast::LocalConstDecl*>(&s)) {
            Atoms atoms;
            if (lc->value) {
                eval(*lc->value, true);
                if (st_.live) atoms = valueAtoms(*lc->value);
            }
            if (const auto d = declSyms_.find(lc); d != declSyms_.end())
                for (Sym sym : d->second) declare(sym, atoms, false, lc->value.get());
            return;
        }
        if (const auto* es = dynamic_cast<const ast::ExpressionStmt*>(&s)) {
            if (es->expr) eval(*es->expr, false);
            return;
        }
        if (const auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s)) {
            assignment(*as);
            return;
        }
        if (const auto* rs = dynamic_cast<const ast::ReturnStmt*>(&s)) {
            if (rs->value) eval(*rs->value, false);
            if (st_.live) checkPins(0);
            noteThrowPoint();
            st_.live = false;
            return;
        }
        if (const auto* ts = dynamic_cast<const ast::ThrowStmt*>(&s)) {
            if (ts->value) eval(*ts->value, false);
            noteThrowPoint();
            st_.live = false;
            return;
        }
        if (const auto* ys = dynamic_cast<const ast::YieldStmt*>(&s)) {
            if (ys->value) eval(*ys->value, false);
            return;
        }
        if (const auto* ds = dynamic_cast<const ast::DiscardStmt*>(&s)) {
            if (ds->value) eval(*ds->value, false);
            return;
        }
        if (const auto* is = dynamic_cast<const ast::IncrementStmt*>(&s)) {
            if (is->target) eval(*is->target, false);
            return;
        }
        if (const auto* ifs = dynamic_cast<const ast::IfStmt*>(&s)) {
            State after = deadState();
            if (ifs->ifBranch.condition) eval(*ifs->ifBranch.condition, false);
            State rest = st_;
            walkBlock(ifs->ifBranch.body);
            join(after, st_);
            for (const auto& branch : ifs->elifBranches) {
                st_ = std::move(rest);
                if (branch.condition) eval(*branch.condition, false);
                rest = st_;
                walkBlock(branch.body);
                join(after, st_);
            }
            st_ = std::move(rest);
            if (ifs->hasElse) walkBlock(ifs->elseBody);
            join(after, st_);
            st_ = std::move(after);
            return;
        }
        if (const auto* ws = dynamic_cast<const ast::WhileStmt*>(&s)) {
            // `while true` leaves by a `break` only.
            const auto* always =
                dynamic_cast<const ast::BoolLiteralExpr*>(ws->condition.get());
            loop([&](State& exit) {
                if (ws->condition) eval(*ws->condition, false);
                if (!(always && always->value)) join(exit, st_);
                loopBody(ws->body, exit);
            });
            return;
        }
        if (const auto* fs = dynamic_cast<const ast::ForStmt*>(&s)) {
            Atoms each;
            if (fs->iterable) {
                eval(*fs->iterable, false);
                if (st_.live) each = elementAtoms(*fs);
            }
            if (fs->withExpr) eval(*fs->withExpr, false);
            loop([&](State& exit) {
                join(exit, st_);
                if (const auto d = declSyms_.find(fs); d != declSyms_.end())
                    for (Sym sym : d->second) declare(sym, each, true);
                loopBody(fs->body, exit);
            });
            return;
        }
        if (const auto* blk = dynamic_cast<const ast::DoEndBlock*>(&s)) {
            walkBlock(blk->body);
            return;
        }
        if (const auto* ts = dynamic_cast<const ast::TryStmt*>(&s)) {
            tryStmt(*ts);
            return;
        }
        if (const auto* cs = dynamic_cast<const ast::CaseStmt*>(&s)) {
            caseArms(cs->scrutinee.get(), cs->arms, false);
            return;
        }
        if (const auto* bs = dynamic_cast<const ast::BreakStmt*>(&s)) {
            leaveLoop(bs->targetLoopOffset, true);
            return;
        }
        if (const auto* cs = dynamic_cast<const ast::ContinueStmt*>(&s)) {
            leaveLoop(cs->targetLoopOffset, false);
            return;
        }
    }

    void leaveLoop(int outward, bool isBreak) {
        noteThrowPoint();  // a `finally` on the way out runs from here
        if (outward >= 0 && static_cast<std::size_t>(outward) < loops_.size()) {
            Loop& target = loops_[loops_.size() - 1 - static_cast<std::size_t>(outward)];
            join(isBreak ? target.brk : target.cont, st_);
        }
        st_.live = false;
    }

    void assignment(const ast::AssignmentStmt& as) {
        if (!as.target) return;
        const bool whole = as.op == ":=";
        if (const auto* tid = dynamic_cast<const ast::IdentifierExpr*>(as.target.get())) {
            Sym target = ctx_.exprSymbol(*tid);
            // A compound assignment reads its target.
            if (!whole && target && tracked(target)) checkUse(target, tid);
            if (as.value) eval(*as.value, true);
            if (!st_.live || !target || !tracked(target)) return;
            Atoms atoms;
            if (as.value) atoms = valueAtoms(*as.value, typeOf(target));
            // The displaced value ends here (§38.3), and the binding lives again.
            consumeAt(tid->span.begin.offset, target);
            if (whole && localHere(target)) st_.dead.erase(target);
            store(target, atoms, whole, as.value.get());
            return;
        }
        Sym root = storeRoot(*as.target);
        if (as.value) eval(*as.value, true);
        if (!st_.live || !root || !as.value) return;
        // A store that lands in the binding's own storage adds what it stores
        // (§39.1 provenance clause 1).
        store(root, valueAtoms(*as.value, ctx_.exprType(*as.target)), false);
    }

    void tryStmt(const ast::TryStmt& ts) {
        // What any exit that is not the normal one leaves with: a `finally` runs
        // from each of them.
        if (ts.hasFinally) throwAccs_.push_back(deadState());
        throwAccs_.push_back(st_);
        walkBlock(ts.body);
        State thrown = std::move(throwAccs_.back());
        throwAccs_.pop_back();
        State after = st_;
        for (const ast::CatchArm& arm : ts.catches) {
            st_ = thrown;
            if (!st_.live) continue;
            if (arm.body)
                if (const auto d = declSyms_.find(arm.body.get()); d != declSyms_.end())
                    for (Sym sym : d->second) declare(sym, Atoms{});
            if (arm.guard) eval(*arm.guard, false);
            if (arm.body) walkStmt(*arm.body);
            join(after, st_);
        }
        if (!ts.hasFinally) {
            st_ = std::move(after);
            return;
        }
        State abrupt = std::move(throwAccs_.back());
        throwAccs_.pop_back();
        if (ts.catches.empty()) join(abrupt, thrown);
        // The `finally` after an exception or a jump: its reads are checked, and
        // what leaves it carries on to the enclosing handlers.
        st_ = std::move(abrupt);
        if (st_.live) walkBlock(ts.finallyBody);
        st_ = std::move(after);
        if (st_.live) walkBlock(ts.finallyBody);
    }
};

void MethodOwnership::traceFunctionValues(
    const std::vector<std::unique_ptr<ast::Stmt>>& body) {
    CapturedSets(*this).traceFunctionValues(body);
}

const ast::Expr* MethodOwnership::functionOperand(const ast::Expr& value) const {
    const ast::Expr* function = peelTopCastBang(&value);
    if (!isFunctionValue(*function)) return &value;  // unboxed by the cast
    const auto* moved = dynamic_cast<const ast::UnaryExpr*>(function);
    return moved && moved->op == "move" && moved->operand
               ? functionOperand(*moved->operand)
               : function;
}

void MethodOwnership::forEachFunctionValue(
    const ast::Expr& value,
    const std::function<void(const ast::Expr&, const ast::Expr&)>& fn) const {
    std::set<const ast::Expr*> seen;
    const std::function<void(const ast::Expr&, const ast::Expr*)> visit =
        [&](const ast::Expr& v, const ast::Expr* written) {
            forEachValueArm(v, [&](const ast::Expr& arm) {
                const ast::Expr* function = functionOperand(arm);
                if (!seen.insert(function).second) return;
                const ast::Expr& at = written ? *written : *function;
                const auto* name =
                    dynamic_cast<const ast::IdentifierExpr*>(function);
                const FunctionValues* held = name ? functionValuesOf(*name) : nullptr;
                if (!held) return fn(*function, at);
                for (const ast::Expr* each : *held) {
                    if (each)
                        visit(*each, &at);
                    else
                        fn(*function, at);  // what the caller passed
                }
            });
        };
    visit(value, nullptr);
}

const FunctionValues* MethodOwnership::functionValuesOf(
    const ast::IdentifierExpr& name) const {
    if (const auto read = functionValuesAt_.find(&name);
        read != functionValuesAt_.end())
        return &read->second;
    const auto ever = functionValuesEver_.find(ctx_.exprSymbol(name));
    return ever == functionValuesEver_.end() ? nullptr : &ever->second;
}

void MethodOwnership::checkCapturedSetFreeze(
    const std::vector<std::unique_ptr<ast::Stmt>>& body) {
    if (consumeSites_.empty()) return;
    CapturedSets(*this).run(body);
}

} // namespace bezel::ownership
