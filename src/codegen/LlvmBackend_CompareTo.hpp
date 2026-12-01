#pragma once

// fix #9444 / #9976 (spec §14.2 *Interface conformance* rule 2 and §22.6,
// v0.361; stdlib §2.8): the ONE `CompareTo` lookup — the element's OWN
// `IComparable<T>.CompareTo(other: T)`.
//
// WHAT IT PICKS. The non-static, single-parameter `CompareTo` of `decl` whose
// parameter type IS `decl` itself (not nullable). `findMethodByName` returns
// the FIRST member of a name, and overloads are legal (§22.6), so a
// `CompareTo(other: int)` declared before `CompareTo(other: E)` was selected
// in its place by the record, generic-record and enum comparator thunks
// (fix #9444) and by the SELECTOR `Min`/`Max` record arm (fix #9976) — and
// (for an `int`-backed enum, whose two overloads share a lowered signature)
// the ABI check could not tell them apart.
//
// WHY A HEADER OF ITS OWN. The lookup is asked from two translation units:
// the comparator thunk builders (LlvmBackend_Calls3.cpp) and the SELECTOR
// `Min`/`Max` arm (LlvmBackend_Calls.cpp, fix #9976). One spelling, not two,
// is what keeps them agreeing — a second copy of the lookup is how the
// SELECTOR arm came to disagree with the thunks in the first place.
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

}  // namespace bezel::codegen
