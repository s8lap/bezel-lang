#pragma once

// fix #10151 (§26.4 *Type-parameter binding*, v0.361): the static type of the
// `this` keyword inside the body of a member of a GENERIC extension block, as
// the block's HEAD spells it (`Pair<V, K>` for `extension Pair<V, K>`).
//
// WHY. §26.4: the head's bare identifiers bind fresh block parameters, bound
// by the receiver POSITIONALLY ("The binding rule applies at any nesting
// depth"). Sema attaches no exprType to `this`, so the receiver-binding sites
// (`Emitter::fieldAddr` in LlvmBackend_Layout.cpp, the receiver arm of
// `Emitter::lowerCallDispatch` in LlvmBackend_Calls2.cpp) used to read the
// receiver CLASS's own parameter names straight from the ambient
// substitution — which, inside an extension body, binds the BLOCK's
// parameter names. A head that permutes the class's names (`extension
// Pair<V, K>` over `class Pair<K, V>`) then laid `this` out at the wrong
// instantiation. The head TypeRef is the receiver's type written in the
// block's own names, so a site that binds the class's parameters from ITS
// arguments (resolved through the active block binding) binds them by
// position — the path an ordinary typed receiver (`q.b`, `q: Pair<V, K>`)
// already takes. Both sites read this ONE function so they cannot disagree.
//
// Kept out of LlvmBackend_impl.hpp on purpose: that header is included by
// every test translation unit (tests/support/aot_support.hpp).
//
// Inputs are the emitter's own state, passed by the two (member) callers:
//   ownerDirect  `thisReceiverOwner().direct` — the extension target of an
//                ordinary or inlined extension body;
//   inFrame      a `thisReceiverFrames_` frame answers for `currentFn_` (a
//                body inlined INTO this function: its `this` is the frame's
//                owner, never the enclosing specialization's receiver);
//   specMs       `currentSpecMethodSymbol_` — a SPECIALIZED body, which
//                buildSpecializedMethodFn never registers in methodFns_ (and
//                for which thisReceiverOwner's last step answers with the
//                CALLER's class, `currentMethod_`, not `this`'s type);
//   substActive  `!genericSubstSemaTy_.empty()`.
// Null when `e` is not `this`, the body is not an extension body, the head
// has no type arguments, or the head has an OPEN position and no binding is
// active (the erased template keeps its placeholder layout, as before). A
// head whose every argument is concrete (§26.4: "a concrete instantiation ...
// binds nothing") names the receiver's instantiation on its own.

#include <string_view>
#include <unordered_map>
#include <vector>

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::codegen {

inline const sema::TypeRef* extensionHeadType(
    const sema::TypeRef* ownerDirect, bool inFrame,
    const sema::MethodSymbol* specMs, bool substActive,
    const sema::SemaContext& ctx) {
    const sema::TypeRef* head = ownerDirect;
    if (!head && !inFrame && specMs && !specMs->parent && specMs->extensionDecl &&
        specMs->extensionDecl->targetType)
        head = ctx.resolvedType(*specMs->extensionDecl->targetType);
    if (!head || head->kind != sema::TypeRef::Kind::Named ||
        !head->declaration || head->genericArgs.empty())
        return nullptr;
    if (!substActive) {
        // fix #10243 (§26.4, v0.361): a head with a CONSTRUCTED argument
        // (`extension Pair<Box<T>, U>`) fixes the SHAPE of the class's
        // parameter at that position even in the erased template (`K` is a
        // `Box<..>`, a pointer, whatever `T` is), so the template must read
        // `this.Av` at that shape or it disagrees with its own declared
        // return type. Only a head made of BARE names (`Pair<V, K>`) is all
        // placeholders, which the template keeps as before.
        bool constructedArg = false;
        bool openArg = false;
        for (const sema::TypeRef* a : head->genericArgs) {
            // An open head position: a bare, declaration-less name.
            if (!a || (a->kind == sema::TypeRef::Kind::Named &&
                       !a->declaration && a->genericArgs.empty()))
                openArg = true;
            else
                constructedArg = true;
        }
        if (openArg && !constructedArg) return nullptr;
    }
    return head;
}

// `this` and `base` both: `base` inside an extension body is the SAME object
// viewed as its base class (§12), so its static type, for the purpose of
// binding a member's owner, is the head too — a member declared on the base
// is reached through `computeAncestorGenericSubst(head, owner)`, which walks
// the inheritance clauses (fix #10211).
inline const sema::TypeRef* extensionHeadThisType(
    const ast::Expr* e, const sema::TypeRef* ownerDirect, bool inFrame,
    const sema::MethodSymbol* specMs, bool substActive,
    const sema::SemaContext& ctx) {
    const auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
    if (!id || (id->name != "this" && id->name != "base")) return nullptr;
    return extensionHeadType(ownerDirect, inFrame, specMs, substActive, ctx);
}

// fix #10243 / #10233 / #10211 / #10242 (§26.4 *Type-parameter binding*, §12,
// §14.1, v0.361): the static type of a member-access chain rooted at `this` or
// `base` inside a GENERIC extension body, as a CONCRETE type: the head
// resolved through the block's binding, every later step re-derived from the
// member's DECLARED type with the member's OWNER bound to the receiver's
// arguments.
//
// WHY. The extension body keeps ONE name-keyed substitution — the BLOCK's
// (`T`, `U` of `extension Pair<Box<T>, U>`). A member's declared type is
// written in its OWNER's vocabulary (`K`, `V` of `class Pair<K, V>`), and the
// two vocabularies collide under a permuted head (`extension Pair<V, K>`) and
// are unrelated under a nested one, so reading the owner's parameters out of
// the block's map by NAME gives the wrong instantiation. Sema's own type for
// `this.p` is the declared type in the owner's names, so it cannot be used
// either. The owner's parameters bind to the receiver's ARGUMENTS:
//   - the owner IS the receiver's class: POSITIONALLY (§26.4);
//   - the owner is an ANCESTOR of the receiver's class (an inherited member):
//     through the inheritance clauses' base type arguments (§12, §14.1), never
//     by position (`class D<A>: Base<string, A>`, `class Der<A, B>: Base<B, A>`).
//
// `subst` is the emitter's `substituteTypeRefLocal`, `ancestor` its
// `computeAncestorGenericSubst`, passed as callables so this header stays free
// of LlvmBackend_impl.hpp (which every test translation unit includes).
//
// A step that is a FIELD or a PROPERTY (the two members that carry a declared
// type and no per-call inference) is stepped through; a method call, an
// indexer, or anything else ends the walk with null, and the caller keeps the
// type sema gave it.
template <class Subst, class Ancestor>
const sema::TypeRef* extensionChainType(
    const ast::Expr* e, const sema::TypeRef* head,
    const sema::SemaContext& ctx,
    const std::unordered_map<std::string_view, const sema::TypeRef*>& ambient,
    Subst subst, Ancestor ancestor) {
    if (!e || !head) return nullptr;
    if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(e)) {
        if (id->name != "this" && id->name != "base") return nullptr;
        return subst(head, ambient);
    }
    const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e);
    if (!ma) return nullptr;
    const sema::TypeRef* recvTy =
        extensionChainType(ma->target.get(), head, ctx, ambient, subst,
                           ancestor);
    if (!recvTy) return nullptr;
    const sema::Symbol* sym = ctx.exprSymbol(*ma);
    const sema::MemberSymbol* member = nullptr;
    const sema::TypeRef* declTy = nullptr;
    if (const auto* fs = dynamic_cast<const sema::FieldSymbol*>(sym)) {
        member = fs;
        if (const auto* fd = dynamic_cast<const ast::FieldDecl*>(fs->decl))
            if (fd->type) declTy = ctx.resolvedType(*fd->type);
    } else if (const auto* ps = dynamic_cast<const sema::PropertySymbol*>(sym)) {
        member = ps;
        if (const auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl))
            if (pd->type) declTy = ctx.resolvedType(*pd->type);
    }
    if (!member || !member->parent || !declTy) return nullptr;
    const std::vector<std::string_view> gpNames =
        sema::genericParamNames(member->parent);
    if (gpNames.empty()) return declTy;
    std::unordered_map<std::string_view, const sema::TypeRef*> binding;
    if (recvTy->kind != sema::TypeRef::Kind::Named || !recvTy->declaration)
        return nullptr;
    if (recvTy->declaration != member->parent) {
        if (!ancestor(recvTy, member->parent, binding)) return nullptr;
    } else {
        if (gpNames.size() != recvTy->genericArgs.size()) return nullptr;
        for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
            if (!recvTy->genericArgs[gi]) return nullptr;
            binding[gpNames[gi]] = recvTy->genericArgs[gi];
        }
    }
    return subst(declTy, binding);
}

// Is `e` a member-access chain whose root is `this` or `base`? Cheap, so a
// caller can skip the head recovery for every ordinary receiver.
inline bool extensionChainRootedAtThis(const ast::Expr* e) {
    while (const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e))
        e = ma->target.get();
    const auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
    return id && (id->name == "this" || id->name == "base");
}

}  // namespace bezel::codegen

// Defines, INSIDE an `Emitter` member function, the lambda `NAME(expr)` that
// answers `extensionChainType` for the body being lowered (null outside a
// generic extension body, for a chain not rooted at `this` / `base`, or when a
// step cannot be proved). A macro rather than a function because the emitter's
// state (`thisReceiverOwner`, `genericSubstSemaTy_`, `substituteTypeRefLocal`,
// `computeAncestorGenericSubst`) is private and the header must stay free of
// LlvmBackend_impl.hpp; the three sites that need it (field address, property
// getter inline, interpolation hole) read ONE definition.
#define BEZEL_EXTENSION_RECEIVER_CHAIN(NAME)                                   \
    auto NAME = [this](const ast::Expr* chainExpr_) -> const sema::TypeRef* {  \
        if (!::bezel::codegen::extensionChainRootedAtThis(chainExpr_))         \
            return nullptr;                                                    \
        const sema::TypeRef* chainHead_ = ::bezel::codegen::extensionHeadType( \
            thisReceiverOwner().direct,                                        \
            !thisReceiverFrames_.empty() &&                                    \
                thisReceiverFrames_.back().fn == currentFn_,                   \
            currentSpecMethodSymbol_, !genericSubstSemaTy_.empty(), ctx_);     \
        if (!chainHead_) return nullptr;                                       \
        return ::bezel::codegen::extensionChainType(                           \
            chainExpr_, chainHead_, ctx_, genericSubstSemaTy_,                 \
            [this](const sema::TypeRef* t,                                     \
                   const std::unordered_map<std::string_view,                  \
                                            const sema::TypeRef*>& m) {        \
                return substituteTypeRefLocal(t, m);                           \
            },                                                                 \
            [this](const sema::TypeRef* r, const sema::TypeSymbol* anc,        \
                   std::unordered_map<std::string_view,                        \
                                      const sema::TypeRef*>& out) {            \
                std::unordered_map<std::string_view, llvm::Type*> ll;          \
                std::unordered_map<std::string_view, const sema::TypeRef*>     \
                    sm;                                                        \
                if (!computeAncestorGenericSubst(r, anc, ll, sm))              \
                    return false;                                              \
                out = std::move(sm);                                           \
                return true;                                                   \
            });                                                                \
    }
