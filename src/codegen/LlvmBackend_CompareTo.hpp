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
// `compareToWitness` answers the full question for any type: the member may be
// inherited from a generic base, and then its body runs under that base's type
// arguments.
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
#include "codegen/SymbolQueries.hpp"
#include "codegen/WitnessResolver.hpp"
#include "sema/GenericParams.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeResolution.hpp"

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

// The `CompareTo` that orders values of `type`: its witness of
// `IComparable<type>`, declared or inherited, with the type arguments its body
// runs under (§14.2 *Interface conformance*, stdlib §2.8). An interface has no body of its
// own to run, so it gives the member of `IComparable`, to be dispatched through
// the itable. The method is null when `type` is nullable or does not conform.
inline WitnessResolver::BoundWitness compareToWitness(
        sema::SemaContext& ctx, const WitnessResolver& witnesses,
        const sema::TypeRef* type) {
    if (!type || type->nullable ||
        type->kind != sema::TypeRef::Kind::Named || !type->declaration)
        return {};
    const sema::TypeSymbol* icomparable = ctx.builtinInterfaceSym("IComparable");
    if (!icomparable) return {};
    sema::MethodSymbol* compareTo =
        symbol_queries::declaredInstanceMethod(icomparable, "CompareTo", 1);
    if (type->declaration->kind != ast::TypeDeclKind::Interface)
        return witnesses.witnessAt(type, compareTo, {type});
    if (!sema::selfComparableIface(ctx, type, icomparable)) return {};
    return {compareTo, {}};
}

// `compareToWitness` for a caller that holds only the declaration of the
// element (the class arms of the collection `Min` / `Max` / `Sort` /
// `Sorted` family): the witness of `IComparable<decl>` at `decl`'s own type
// parameters, declared or inherited (§14.2 *Interface conformance* rule 1).
// Among overloads (§22.6) it is the one that takes `decl`, also where a generic
// base writes it as its own type parameter (§11.2). Only the member is given:
// such a caller derives the type arguments of a generic base from the element
// type it holds. A class that is ordered only by its base's
// `CompareTo(other: Base)` has no witness and keeps the member of that name,
// as in the comparator thunk; so does an interface, whose callers dispatch
// through the itable themselves.
inline sema::MethodSymbol* classCompareToMember(
        sema::SemaContext& ctx, const WitnessResolver& witnesses,
        const sema::TypeSymbol* decl) {
    if (!decl) return nullptr;
    if (decl->kind == ast::TypeDeclKind::Class) {
        sema::TypeRef* self = ctx.makeTypeRef();
        self->kind = sema::TypeRef::Kind::Named;
        self->declaration = const_cast<sema::TypeSymbol*>(decl);
        for (std::string_view name : sema::genericParamNames(decl)) {
            sema::TypeRef* param = ctx.makeTypeRef();
            param->kind = sema::TypeRef::Kind::Named;
            param->importedName = name;
            self->genericArgs.push_back(param);
        }
        if (sema::MethodSymbol* witness =
                compareToWitness(ctx, witnesses, self).method)
            return witness;
    }
    return witnesses.findMethodByName(decl, "CompareTo");
}

}  // namespace bezel::codegen
