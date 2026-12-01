#pragma once

// stdlib §4.19 / spec §3.6 rule 2 (issue #9238): `FrozenArray<T>`'s
// element-type restriction.
//
// stdlib §4.19 (v0.361) declares `public class FrozenArray<T>: IEnumerable<T>`
// and states:
//
//   "`T` is restricted by the compiler to **sendable value types and
//   `string`** (a compiler-intrinsic restriction in the `Atomic<T>` style,
//   checked at instantiation per language spec §3.6): *'FrozenArray<T>
//   requires a sendable value type or string; T is not eligible. For class
//   elements, frozen ownership trees are a designed future extension.'*"
//
// The restriction is a PER-INSTANTIATION check (spec §3.6 rule 2): it is read
// at every site that names `FrozenArray<T>` — a typed local, a field, a
// parameter, a return type, an alias, a type argument, and the
// `FrozenArray<T>.From(…)` factory call — and the instantiation whose
// element type is neither a sendable value type nor `string` is REJECTED at
// that site.
//
// The predicate and the diagnostic live HERE so that the three spellings —
// the TYPE position (`Resolver::resolveNamed`), the factory-call position
// (`Resolver::resolveTypesInExpr`'s `IdentifierExpr` arm) and the bare,
// type-inferred factory-call position (ExprTypecheck) — cannot give
// different answers for the same element type: the #1463 name-list-skew
// lesson.
//
// A USER-declared `class FrozenArray<T>` is NOT the built-in and is not
// restricted here (a user declaration wins the bare name — §2.2): each
// caller decides that for itself, because only the caller knows the scope
// (the resolver) or the resolved symbol (the expression checker).

#include <string>

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Sendability.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// stdlib §4.19's diagnostic, VERBATIM (the stdlib quotes it), plus this
// tree's usual citation suffix.
inline void reportFrozenArrayElementRejected(SemaContext& ctx,
                                             SourceLocation loc) {
    ctx.diagnostics().report(
        Severity::Error, loc,
        "FrozenArray<T> requires a sendable value type or string; T is not "
        "eligible. For class elements, frozen ownership trees are a designed "
        "future extension. (stdlib \xC2\xA7""4.19, #9238)");
}

// The verdict on an element type, read at an instantiation site.
enum class FrozenArrayElement {
    Eligible,   // a sendable value type, or `string` (§4.19)
    Ineligible, // neither — the instantiation is rejected
    Undecided,  // an unresolved generic parameter: the verdict belongs to
                 // the instantiation that binds it (§3.6 rule 2)
};

inline FrozenArrayElement frozenArrayElementVerdict(const TypeRef* el,
                                                    SemaContext& ctx) {
    if (!el) return FrozenArrayElement::Undecided;
    switch (el->kind) {
    case TypeRef::Kind::Error:
        // Resolution already failed: suppress the cascade.
        return FrozenArrayElement::Undecided;
    case TypeRef::Kind::Primitive:
        // §30.14: every primitive but `Object` is a sendable value type, and
        // `string` is one too. `Object` is the root CLASS (§3.4, #5250).
        if (el->primitive == PrimitiveType::Object)
            return FrozenArrayElement::Ineligible;
        return FrozenArrayElement::Eligible;
    case TypeRef::Kind::Unit:
        // The unit type is a sendable value type (§30.14: no state).
        return FrozenArrayElement::Eligible;
    case TypeRef::Kind::Function:
        // §30.14: a function-typed value is NEVER sendable ("their captures
        // are borrows of the origin domain's scopes").
        return FrozenArrayElement::Ineligible;
    case TypeRef::Kind::InlineArray:
        // A value type; §30.14 makes it sendable iff its element is.
        return isSendableType(el, ctx) ? FrozenArrayElement::Eligible
                                       : FrozenArrayElement::Ineligible;
    case TypeRef::Kind::Named: {
        // A VALUE type is a record, an enum, a choice (§35), a primitive, an
        // inline array or the unit type (spec §14.2's `value` row), plus the
        // stdlib's own value builtins (DateTime, TimeSpan, Guid, Range<T>,
        // IntPtr, …) — which are RECORDS (spec §14.2's #8591 note). A class
        // or an interface is NOT a value type, and stdlib §4.19 excludes both
        // ("For class elements, frozen ownership trees are a designed future
        // extension").
        if (isStdlibValueBuiltinType(el)) {
            // UNDECIDED, not weighed by `isSendableType` (fix-forward of
            // #9238's false rejections: `Range<int>`, `DateTime`, `TimeSpan`,
            // `DateOnly`, `TimeOnly`, `Guid`). Their sendability is an OPEN
            // owner question (#10002: stdlib states none and
            // `isSendableType` answers "no"), and §4.19's text
            // ("sendable value types") does not decide it for them: the
            // pre-#9238 compiler admitted every one, and a rejection here
            // would be a rejection no spec sentence requires. The verdict
            // stays with the pre-#9238 behaviour (admit) until #10002 is
            // ruled.
            return FrozenArrayElement::Undecided;
        }
        const TypeSymbol* decl = el->declaration;
        if (decl) {
            switch (decl->kind) {
            case ast::TypeDeclKind::Record:
            case ast::TypeDeclKind::Enum:
            case ast::TypeDeclKind::Choice:
                // A GENERIC user type's own sendability is NOT decidable
                // here: the §30.14 computation reads a generic type's field
                // types UNSUBSTITUTED (MEASURED on the house's own
                // `where X: sendable` path: `record Box<T>(Value: T)` is
                // rejected at `Box<int>`, with "field `Value` has type `T`
                // that is not sendable" — a pre-existing defect of the
                // sendability computation, #9982). A REJECTION
                // here would therefore be a false reject of a legal program
                // — §4.19 admits `Box<int>`, a sendable value type — so the
                // verdict is DEFERRED for a generic user type, and #9982
                // carries the residual (a generic record holding a
                // class reference is admitted here too).
                if (!decl->genericParams.empty())
                    return FrozenArrayElement::Undecided;
                // A value type; §30.14 makes it sendable iff it is not
                // borrow-bearing (§9.7) and not move-only (§15.3).
                return isSendableType(el, ctx) ? FrozenArrayElement::Eligible
                                               : FrozenArrayElement::Ineligible;
            case ast::TypeDeclKind::Class:
            case ast::TypeDeclKind::Interface:
                // A class or an interface is not a value type, and §4.19
                // excludes both — that does not depend on any type
                // argument, so a generic class is rejected too.
                return FrozenArrayElement::Ineligible;
            }
            return FrozenArrayElement::Ineligible;
        }
        // No TypeSymbol: a built-in type (the stdlib value builtins keep
        // `declaration == null` on purpose — #1463) or a generic-parameter
        // reference.
        if (el->isResolvedTypeParam())
            return FrozenArrayElement::Undecided;
        if (el->headName() == "Type")
            // §28.9: the runtime `Type` token is a runtime-managed reference
            // type, like `string` and a function value.
            return FrozenArrayElement::Ineligible;
        // Any other built-in that carries no TypeSymbol is a CLASS
        // (`Array<T>`, `Stopwatch`, `Mutex`, …) — §4.19 excludes class
        // elements.
        return FrozenArrayElement::Ineligible;
    }
    }
    return FrozenArrayElement::Undecided;
}

}  // namespace bezel::sema
