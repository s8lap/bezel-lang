#include "codegen/PrimaryCtorSlots.hpp"

#include <algorithm>
#include <memory>
#include <vector>

#include "codegen/ExprQueries.hpp"
#include "codegen/LlvmBackend_impl.hpp"
#include "codegen/RefCounting.hpp"
#include "codegen/TypeInstantiator.hpp"

namespace bezel::codegen {

using expr_queries::throughAsAndBang;

namespace {

// Getters and methods that return each other's results: how many are followed.
constexpr int kMaxForwards = 8;

using Body = std::vector<std::unique_ptr<ast::Stmt>>;

// The values that `return` statements in `s` give back.
void collectReturns(const ast::Stmt* s, std::vector<const ast::Expr*>& out) {
    auto all = [&](const Body& body) {
        for (const auto& inner : body) collectReturns(inner.get(), out);
    };
    if (auto* r = dynamic_cast<const ast::ReturnStmt*>(s)) {
        out.push_back(r->value.get());
    } else if (auto* is = dynamic_cast<const ast::IfStmt*>(s)) {
        all(is->ifBranch.body);
        for (const auto& b : is->elifBranches) all(b.body);
        all(is->elseBody);
    } else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s)) {
        all(ws->body);
    } else if (auto* fs = dynamic_cast<const ast::ForStmt*>(s)) {
        all(fs->body);
    } else if (auto* d = dynamic_cast<const ast::DoEndBlock*>(s)) {
        all(d->body);
    } else if (auto* ts = dynamic_cast<const ast::TryStmt*>(s)) {
        all(ts->body);
        for (const auto& c : ts->catches) collectReturns(c.body.get(), out);
        all(ts->finallyBody);
    } else if (auto* cs = dynamic_cast<const ast::CaseStmt*>(s)) {
        for (const auto& arm : cs->arms) all(arm.stmts);
    }
}

// The expressions that the body of a method or a getter returns. Empty when it
// has no body here, or returns nothing.
std::vector<const ast::Expr*> returnsOf(const ast::Node* decl) {
    std::vector<const ast::Expr*> out;
    if (auto* md = dynamic_cast<const ast::MethodDecl*>(decl)) {
        if (md->exprBody) out.push_back(md->exprBody.get());
        for (const auto& s : md->stmts) collectReturns(s.get(), out);
    } else if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(decl)) {
        if (pd->exprBody) out.push_back(pd->exprBody.get());
        for (const auto& a : pd->accessors) {
            if (a.isSet) continue;
            if (a.exprBody) out.push_back(a.exprBody.get());
            for (const auto& s : a.stmts) collectReturns(s.get(), out);
        }
    }
    return out;
}

}  // namespace

bool PrimaryCtorSlots::holdsBox(const sema::TypeSymbol* owner,
                                const sema::FieldSymbol* fs) const {
    if (!owner || owner->kind != ast::TypeDeclKind::Class || !fs ||
        !fs->posParam || fs->posParam->modifier == "owned" ||
        !em_.isObjectOrInterfaceTarget(em_.recordMemberType(fs)))
        return false;
    // The module that declares a generic class has no disposer for the
    // instantiations of another module.
    if (em_.ctx_.isImported(owner)) return owner->genericParams.empty();
    return em_.isDynBoxStorageMember(fs) || em_.isBoxStorageMember(fs);
}

const sema::FieldSymbol* PrimaryCtorSlots::slotFor(
        const sema::TypeSymbol* t, const std::vector<ast::CallArgument>& args,
        std::size_t arg) {
    if (!t->hasPositionalFields || arg >= args.size()) return nullptr;
    const std::vector<const sema::Symbol*> slots =
        sema::recordPositionalFieldSymbols(t);
    // §22.5: a positional argument precedes the named ones.
    const std::string_view name = args[arg].name;
    for (std::size_t i = 0; i < slots.size(); ++i) {
        auto* fs = static_cast<const sema::FieldSymbol*>(slots[i]);
        if (name.empty() ? i == arg : fs->posParam && fs->posParam->name == name)
            return fs;
    }
    return nullptr;
}

bool PrimaryCtorSlots::reachesConstructor(const sema::TypeSymbol* t,
                                          const sema::Symbol* parameter) const {
    const sema::TypeSymbol* base = symbol_queries::baseClassOf(t);
    const std::vector<ast::CallArgument>* args = sema::primaryBaseCtorArgsOf(t);
    if (!base || !args) return false;
    for (std::size_t i = 0; i < args->size(); ++i) {
        const ast::Expr* arg =
            expr_queries::throughAsAndBang((*args)[i].value.get());
        if (!arg || em_.ctx_.exprSymbol(*arg) != parameter) continue;
        if (em_.ctorForArgs(base, *args)) return true;
        const sema::FieldSymbol* slot = slotFor(base, *args, i);
        if (slot && reachesConstructor(base, slot)) return true;
    }
    return false;
}

bool PrimaryCtorSlots::holdsArgument(const ast::NewExpr& ne,
                                     std::size_t arg) const {
    const sema::TypeRef* ty = em_.ctx_.exprType(ne);
    const sema::TypeSymbol* t = ty ? ty->declaration : nullptr;
    if (!t || em_.ctorForArgs(t, ne.args)) return false;
    const sema::FieldSymbol* slot = slotFor(t, ne.args, arg);
    return holdsBox(t, slot) && !reachesConstructor(t, slot);
}

bool PrimaryCtorSlots::bodiesReturnReleased(const sema::Symbol* member,
                                            int depth) const {
    std::vector<const sema::Symbol*> bodies;
    auto* ms = dynamic_cast<const sema::MethodSymbol*>(member);
    auto* ps = dynamic_cast<const sema::PropertySymbol*>(member);
    if (ms ? em_.closureRefParamDynamicallyDispatched(ms)
           : ps && symbol_queries::isVirtualProperty(ps)) {
        // §12.1: any member of this name may be the one that runs.
        for (const auto& sym : em_.ctx_.symbols()) {
            if (sym->name != member->name) continue;
            auto* m = dynamic_cast<const sema::MethodSymbol*>(sym.get());
            if (ms ? m && m->params.size() == ms->params.size()
                   : dynamic_cast<const sema::PropertySymbol*>(sym.get()) !=
                         nullptr)
                bodies.push_back(sym.get());
        }
    } else {
        bodies.push_back(member);
    }
    bool any = false;
    for (const sema::Symbol* b : bodies) {
        if (dynamic_cast<const sema::PropertySymbol*>(b) &&
            sema::hasAstAutoPropertyDecl(b)) {
            if (!memberReleases(b, depth)) return false;
            any = true;
        }
        for (const ast::Expr* r : returnsOf(b->decl)) {
            if (!sourceReleases(r, depth)) return false;
            any = true;
        }
    }
    return any;
}

bool PrimaryCtorSlots::memberReleases(const sema::Symbol* member,
                                      int depth) const {
    auto* fs = dynamic_cast<const sema::FieldSymbol*>(member);
    auto* ps = dynamic_cast<const sema::PropertySymbol*>(member);
    if (!fs && !ps) return false;
    if (em_.isBoxStorageMember(member) || em_.isDynBoxStorageMember(member))
        return true;
    if (!em_.isObjectOrInterfaceTarget(em_.recordMemberType(member)))
        return false;
    if (fs) {
        // A static field keeps what it refers to (§37.8).
        if (em_.isStaticField(fs)) return true;
        return em_.ctx_.isImported(fs) && fs->parent &&
               fs->parent->kind == ast::TypeDeclKind::Class;
    }
    if (ps->isIndexer || em_.ctx_.isImported(ps)) return false;
    if (sema::hasAstAutoPropertyDecl(ps) && !symbol_queries::isVirtualProperty(ps))
        return em_.isStaticProperty(ps);
    return bodiesReturnReleased(ps, depth);
}

bool PrimaryCtorSlots::sourceReleases(const ast::Expr* e, int depth) const {
    if (!e || depth > kMaxForwards) return false;
    e = throughAsAndBang(e);
    // Every arm must lend: a box that an arm makes brings its own reference,
    // and a second one would never be given back. An arm that is `null` or
    // throws brings no box.
    auto armLends = [&](const ast::Expr* arm) {
        return expr_queries::isNullLiteral(arm) ||
               dynamic_cast<const ast::ThrowExpr*>(arm) != nullptr ||
               sourceReleases(arm, depth);
    };
    if (auto* b = dynamic_cast<const ast::BinaryExpr*>(e))
        return b->op == "??" && armLends(b->left.get()) &&
               armLends(b->right.get());
    if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(e))
        return armLends(c->thenValue.get()) && armLends(c->elseValue.get());
    if (auto* c = dynamic_cast<const ast::CaseExpr*>(e))
        return std::all_of(c->arms.begin(), c->arms.end(),
                           [&](const ast::CaseArm& arm) {
                               return armLends(arm.exprBody.get());
                           });
    if (auto* call = dynamic_cast<const ast::CallExpr*>(e)) {
        auto* ms = dynamic_cast<const sema::MethodSymbol*>(
            call->callee ? em_.ctx_.exprSymbol(*call->callee) : nullptr);
        return ms && !em_.ctx_.isImported(ms) &&
               !em_.isUserMethodBoxReturnCall(e) &&
               bodiesReturnReleased(ms, depth + 1);
    }
    if (!dynamic_cast<const ast::IdentifierExpr*>(e) &&
        !dynamic_cast<const ast::MemberAccessExpr*>(e))
        return false;
    const sema::Symbol* sym = em_.ctx_.exprSymbol(*e);
    auto* loc = dynamic_cast<const sema::LocalSymbol*>(sym);
    if (!loc) return memberReleases(sym, depth + 1);
    const ast::Node* decl = loc->decl;
    // §29.3: the body of an iterator has no release for its box locals.
    if (em_.boxReleaseEligible_.count(decl) &&
        em_.boxReleaseEligibleFn_ == em_.currentFn_)
        return true;
    if (auto it = stores_.find(decl); it != stores_.end()) return it->second > 1;
    if (em_.isPlusOneBoxProducer(decl)) return false;
    // LOCALDECL-ONLY: a `const` local is never assigned (§21.1).
    auto* var = dynamic_cast<const ast::LocalDecl*>(decl);
    if (var && em_.boxBorrowPinAssigned_.count(var)) return true;
    // A second name for what its initializer reads.
    return sourceReleases(Emitter::localDeclInitView(decl).init, depth + 1);
}

llvm::Value* PrimaryCtorSlots::store(llvm::StructType* objectTy,
                                     llvm::Value* object,
                                     const sema::FieldSymbol* fs,
                                     llvm::Value* v, const ast::Expr* src,
                                     const TypeSubstitution::Bindings& srcScope,
                                     bool outlived) {
    llvm::IRBuilder<>& b = em_.builder_;
    const unsigned slot = em_.fieldIndex_.find(fs)->second;
    const sema::TypeRef* declared = em_.recordMemberTypeResolved(fs);
    const sema::TypeRef* slotTy =
        em_.types_->substitute(declared, em_.subst_.semaTypes());
    // §5.1: the conversion of the argument to the type of the parameter.
    v = em_.convertToDeclaredType(v, declared, src);
    if (src) {
        // §8.6: a value where `Object` or an interface is expected is boxed.
        llvm::Value* outerMint = em_.lastBoxMint_;
        em_.lastBoxMint_ = nullptr;
        {
            TypeSubstitution::Scope scope(em_.subst_, srcScope);
            v = em_.boxForTarget(v, slotTy, src);
        }
        const bool minted = v == em_.lastBoxMint_;
        em_.lastBoxMint_ = outerMint;
        if (!minted && holdsBox(fs->parent, fs) && sourceReleases(src))
            em_.emitObjectSlotBoxOp(v, /*retain=*/true);
        // §29.11: the view of a collection at an `IEnumerable<T>` parameter.
        // The object keeps it, so the scope of the argument disposes it only
        // where the object does not outlive that scope.
        std::vector<Emitter::Disposal> kept;
        std::vector<llvm::AllocaInst*> ownedWraps;
        v = em_.wrapEnumerableArg(v, slotTy,
                                  fs->posParam ? fs->posParam->modifier : "",
                                  src, ownedWraps, /*minted=*/nullptr,
                                  outlived ? &kept : nullptr);
        em_.dischargeOwnedArgWraps(ownedWraps);
    }
    v = em_.coerceNumericToType(v, objectTy->getElementType(slot),
                                src && em_.isUnsignedTargetExpr(*src));
    // §37.8: a `string` slot, also one declared `T` at `T := string` (§14.1),
    // has a reference of its own. A new string brings one.
    if (v->getType()->isPointerTy() &&
        (em_.isStringStorageMember(fs) ||
         em_.isTypeParamStringStorageMember(fs)) &&
        !(src && em_.isPlusOneStringProducer(src)))
        em_.refs_->emitStringRetain(v);
    em_.forwardIntoHeapSlot(em_.followManaged(ManagedValue{}, v), src);
    b.CreateStore(v, b.CreateStructGEP(objectTy, object, slot));
    return v;
}

}  // namespace bezel::codegen
