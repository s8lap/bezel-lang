#pragma once

// fix #9444 / #9976 / #9991 (spec §14.2 *Interface conformance* rules 1 and 2
// and §22.6, v0.361; stdlib §2.8): the `IComparable<T>.CompareTo` lookups — the element's
// OWN `IComparable<T>.CompareTo(other: T)`.
//
// WHAT IT PICKS. `selfCompareToOverload` picks the non-static,
// single-parameter `CompareTo` of `decl` whose parameter type IS `decl`
// itself (not nullable). `findMethodByName` returns the FIRST member of a
// name, and overloads are legal (§22.6), so a `CompareTo(other: int)`
// declared before `CompareTo(other: E)` was selected in its place by the
// record, generic-record and enum comparator thunks (fix #9444), by the
// SELECTOR `Min`/`Max` record arm (fix #9976) and by the `Math.Min`/`Max`/
// `Clamp` intrinsic's operand arm (fix #9991) — and (for an `int`-backed
// enum, whose two overloads share a lowered signature) the ABI check could
// not tell them apart.
//
// `convertibleCompareToOverload` (fix #9991) picks the CLASS variant of the
// same decision: a class's witness may be declared at a type the class
// CONVERTS TO (an interface it implements, or a base class's type), so its
// parameter is not the class's own type.
//
// WHY A HEADER OF ITS OWN. The lookup is asked from two translation units:
// the comparator thunk builders (LlvmBackend_Calls3.cpp) and the SELECTOR
// `Min`/`Max` / `Math.Min`-`Max`-`Clamp` arms (LlvmBackend_Calls.cpp, fixes
// #9976 and #9991). One spelling, not two, is what keeps them agreeing — a
// second copy of the lookup is how the SELECTOR arm came to disagree with the
// thunks in the first place.
// `LlvmBackend_impl.hpp` is included by EVERY `LlvmBackend_*` translation
// unit (CLAUDE.md, *Style and conventions*: "Avoid gratuitous edits to
// widely-included headers"), so the helper lives here and is included by
// exactly those two units.
//
// `hasFn` is the caller's "this member has a compiled body" test
// (`methodFns_.count`), the same demand `findMethodByName` makes. Null when
// `decl` declares no such overload; the caller treats that as "not
// comparable", exactly as it does for a type with no `CompareTo`.

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeResolution.hpp"

#include <vector>

namespace bezel::codegen {

template <class HasFn>
sema::MethodSymbol* selfCompareToOverload(sema::SemaContext& ctx,
                                           const sema::TypeSymbol* decl,
                                           HasFn&& hasFn) {
    if (!decl) return nullptr;
    for (sema::Symbol* m : decl->members) {
        auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
        if (!ms || ms->isOperator || ms->name != "CompareTo" ||
            ms->params.size() != 1 || !hasFn(ms))
            continue;
        bool isStatic = false;
        for (auto mod : ms->modifiers)
            if (mod == "static") isStatic = true;
        if (isStatic) continue;
        const auto* ps = dynamic_cast<const sema::ParameterSymbol*>(ms->params[0]);
        if (!ps) continue;
        const sema::TypeRef* formal =
            ps->declType ? ctx.resolvedType(*ps->declType) : ps->resolvedDeclType;
        if (formal && !formal->nullable &&
            formal->kind == sema::TypeRef::Kind::Named &&
            formal->declaration == decl)
            return ms;
    }
    return nullptr;
}

// fix #9991 (spec §14.2 *Interface conformance* rule 1 and §22.6, v0.361):
// the CLASS variant of the same decision. A CLASS's `IComparable` witness may
// be declared at a type the class CONVERTS TO rather than at the class's own
// type:
//
//   * at an INTERFACE type the class implements — §14.2 rule 1's "the class
//     declares the matching members": `class Node: IFoo` with
//     `CompareTo(other: IFoo)`, for `interface IFoo: IComparable<IFoo>`;
//   * at a BASE CLASS's type — rule 1's "inherited (a base class declares
//     them)".
//
// Such a witness's parameter is NOT the declaring type, so
// `selfCompareToOverload` does not see it. It is still a legal witness: the
// class's receiver is a POINTER (CG19), so the operand is passed as that
// base/interface — a reference conversion (§5.1), never a re-typed value.
//
// `chain` is the class and its base classes, most derived first; `byRef` is
// the set of declarations the class converts to (its base classes and the
// interfaces it lists in its inheritance clause, §11.1 / §12). The witness is
// single-parameter `CompareTo` of the chain whose parameter is one of `byRef`.
// Null when the chain declares no such overload; the caller then falls back to
// the §14.2 rule-3 INTERFACE substitution.
//
// A self-typed witness (`selfCompareToOverload`) is ALWAYS preferred: this
// lookup answers only the shapes that one cannot express, so the first-by-name
// overload can never displace the matching member (§22.6).
template <class HasFn>
sema::MethodSymbol* convertibleCompareToOverload(
        sema::SemaContext& ctx,
        const std::vector<const sema::TypeSymbol*>& chain,
        const std::vector<const sema::TypeSymbol*>& byRef,
        HasFn&& hasFn) {
    // fix #9991 (fix-forward; §11.2, v0.361): the NULLABLE widening
    // (`CompareTo(other: IFoo?)`) is a legal witness for a class, as it is in
    // `classSelfCompareToOverload` (fix #9974): a class reference lowers to a
    // `ptr` either way. The exact form wins; the first widened one is kept.
    sema::MethodSymbol* widened = nullptr;
    for (const sema::TypeSymbol* c : chain) {
        if (!c) continue;
        for (sema::Symbol* m : c->members) {
            auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
            if (!ms || ms->isOperator || ms->name != "CompareTo" ||
                ms->params.size() != 1 || !hasFn(ms))
                continue;
            bool isStatic = false;
            for (auto mod : ms->modifiers)
                if (mod == "static") isStatic = true;
            if (isStatic) continue;
            const auto* ps =
                dynamic_cast<const sema::ParameterSymbol*>(ms->params[0]);
            if (!ps) continue;
            const sema::TypeRef* formal =
                ps->declType ? ctx.resolvedType(*ps->declType)
                             : ps->resolvedDeclType;
            if (!formal || formal->kind != sema::TypeRef::Kind::Named ||
                !formal->declaration)
                continue;
            for (const sema::TypeSymbol* d : byRef) {
                if (d != formal->declaration) continue;
                if (!formal->nullable) return ms;
                if (!widened) widened = ms;
            }
        }
    }
    return widened;
}

}  // namespace bezel::codegen
