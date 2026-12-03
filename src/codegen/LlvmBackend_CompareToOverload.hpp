#pragma once

// fix #9974 (spec §14.2 *Interface conformance* rule 2, §22.6, §11.2, v0.361;
// stdlib §2.8 / §4.4): the ONE `IComparable<T>.CompareTo` lookup for a CLASS element — the
// overload whose parameter IS the element type.
//
// WHAT IT PICKS. The non-static, single-parameter `CompareTo` of `decl`
// whose parameter type IS `decl` itself: the exact form
// (`CompareTo(other: C)`) first, then the NULLABLE widening
// (`CompareTo(other: C?)`) that §11.2 admits for an `IComparable<C>`
// obligation. A class reference's nullability does not change the ABI —
// both lower to a `ptr` — so both spellings are the "self-typed" overload.
//
// WHY IT IS NEEDED. `findMethodByName` returns the FIRST member of a name,
// and overloads are legal (§22.6), so a `CompareTo(other: int)` declared
// before `CompareTo(other: C)` was selected in its place by the CLASS
// comparator thunk (`buildObjectCompareToThunk`) and by the class arms of
// `Array<T>.Sort()` / `Sorted()` / `Min()` / `Max()` and of `Math.Min` /
// `Max` / `Clamp`. The `int` overload's ABI is `int CompareTo(ptr, i32)`,
// so the ordering call passed the ELEMENT POINTER where the callee wanted
// an `i32`: the IR verifier aborted the compiler ("Call parameter type does
// not match function signature!"), and the program never ran.
//
// §14.2 *Interface conformance* rule 2 is the authority for WHICH member a
// conforming type declares: the one whose parameter is `T`. Sema already
// resolves the `IComparable<T>` obligation that way — a class that declares
// ONLY `CompareTo(other: int)` is REJECTED by sema ("parameter types must
// match exactly … only the T -> T? nullability widening admitted",
// §11.2) — so the member this lookup picks is the very one sema matched.
//
// WHY A HEADER OF ITS OWN. The lookup is asked from two translation units:
// the comparator thunk builder (LlvmBackend_Calls3.cpp) and the collection /
// builtin class arms (LlvmBackend_Calls.cpp). One spelling, not two, is what
// keeps them agreeing. `LlvmBackend_impl.hpp` is included by EVERY
// `LlvmBackend_*` translation unit (CLAUDE.md, *Style and conventions*:
// "Avoid gratuitous edits to widely-included headers"), so the helper lives
// here and is included by exactly those two units.
//
// `hasFn` is the caller's "this member has a compiled body" test
// (`methodFns_.count`), the same demand `findMethodByName` makes. Null when
// `decl` declares no self-typed overload; the caller then falls back to
// `findMethodByName`, so every shape that lowers today lowers exactly as
// before.
//
// NOT the record/enum/generic-record lookup: that one (fix #9444) admits
// only the EXACT (`decl`, not `decl?`) form, because a record's
// `CompareTo` takes the record's own BYTES and the §11.2 widening is not
// admitted for a record's `IComparable<R>` obligation. This header's
// NULLABLE admission is the CLASS rule, and the two are deliberately
// separate spellings of two different rules.

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeResolution.hpp"

namespace bezel::codegen {

// fix #9974: the CLASS element's self-typed `CompareTo` — the overload whose
// parameter type IS `decl`. Null when `decl` declares none.
template <class HasFn>
sema::MethodSymbol* classSelfCompareToOverload(
        sema::SemaContext& ctx, const sema::TypeSymbol* decl,
        HasFn&& hasFn) {
    if (!decl) return nullptr;
    sema::MethodSymbol* widened = nullptr;
    for (sema::Symbol* m : decl->members) {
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
            ps->declType ? ctx.resolvedType(*ps->declType) : ps->resolvedDeclType;
        if (!formal || formal->kind != sema::TypeRef::Kind::Named ||
            formal->declaration != decl)
            continue;
        // The exact form wins over the §11.2 NULLABLE widening.
        if (!formal->nullable) return ms;
        if (!widened) widened = ms;
    }
    return widened;
}

// fix #9974: the CLASS element's `CompareTo` — the self-typed overload above,
// or (when the class declares no such overload) the FIRST member of that
// name, `findByName` — `findMethodByName`, the lookup every class arm used
// before this fix. The fallback keeps every shape that lowers today
// (an INHERITED `CompareTo`, an interface's own member) exactly as it was.
template <class HasFn, class FindByName>
sema::MethodSymbol* classCompareToOverload(
        sema::SemaContext& ctx, const sema::TypeSymbol* decl,
        HasFn&& hasFn, FindByName&& findByName) {
    if (sema::MethodSymbol* ms = classSelfCompareToOverload(ctx, decl, hasFn))
        return ms;
    if (!decl) return nullptr;
    return findByName(decl);
}

}  // namespace bezel::codegen
