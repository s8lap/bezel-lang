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

// Is `e` a member-access chain whose root is `this` or `base`? Cheap, so a
// caller can skip the head recovery for every ordinary receiver.
//
// fix #10432 (§7.5 / §7.8 / §26.4, v0.361): the null-forgiving `!`
// (`ast::PostfixBangExpr`) and the null-conditional `?.`
// (`ast::NullCondMemberExpr`) are part of the chain's SPELLING, not its end:
// `this.pn!.Bv` and `this.pn?.Bv` name the SAME receiver as `this.pn`
// (§7.8: "`x!` asserts non-nullness ... the result is the non-nullable form
// of the expression"; §7.5: the null-conditional access reads the member of
// the same receiver). Stepping through them is what lets the chain walker
// type the receiver POSITIONALLY (§26.4) instead of falling back to sema's
// name-bound spelling.
inline bool extensionChainRootedAtThis(const ast::Expr* e) {
    while (e) {
        if (const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e)) {
            e = ma->target.get();
            continue;
        }
        if (const auto* nm = dynamic_cast<const ast::NullCondMemberExpr*>(e)) {
            e = nm->target.get();
            continue;
        }
        if (const auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(e)) {
            e = pb->operand.get();
            continue;
        }
        break;
    }
    const auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
    return id && (id->name == "this" || id->name == "base");
}

}  // namespace bezel::codegen
