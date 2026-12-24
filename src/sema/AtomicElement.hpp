#pragma once

// stdlib §6.4 / spec §14.1 (issue #10986): `Atomic<T>`'s and
// `AtomicInteger<T>`'s ELEMENT restriction.
//
// stdlib §6.4 (v0.376) declares:
//
//     /// Compiler-intrinsic; T restricted to cell-sized primitive types.
//     public class Atomic<T> where T: value
//       public constructor(initial: T);
//       …
//
// and states: "`T` is restricted by the compiler to the primitive types
// `bool`, `char`, `byte`, `sbyte`, `short`, `ushort`, `int`, `uint`, `long`,
// `ulong`, `IntPtr`, and `UIntPtr`. This restriction is stricter than the
// `where T: value` constraint expressed in the declaration and is enforced as
// a compiler-intrinsic rule. Instantiating `Atomic<T>` with any type outside
// that list — a user-defined record, an enum, a floating-point type, or any
// other value type (the admitted `IntPtr`/`UIntPtr` are themselves intrinsic
// records, §10.0 — hence "outside that list", not "records") — is a compile
// error".
//
// `AtomicInteger<T>`'s set is the INTEGER subset of it: `byte`, `sbyte`,
// `short`, `ushort`, `int`, `uint`, `long`, `ulong` — "`bool`, `char`,
// `IntPtr`, and `UIntPtr` are not eligible".
//
// stdlib §6.4 (v0.377) adds, of the message §6.4 quotes: "As in §4.19, `T`
// in the message stands for the type argument" (fix #10922) — so the `T` of
// the quoted message is the ARGUMENT, not the type parameter.
//
// §14.1 (v0.376) is what makes the restriction a rule about the TYPE and not
// about the constructor: "A generic type is instantiated by being NAMED, not
// only by being constructed: a constructed type in a field, local, parameter,
// or return type annotation, in a base clause or interface list, in a `where`
// bound, in a choice payload or inline-array element type, in a type alias
// (§27.8), or AS A TYPE ARGUMENT of another constructed type is an
// instantiation site, as are a `new` expression, …". So `Chk<Atomic<Box<K>>>`
// names `Atomic<Box<K>>` — an instantiation — and the restriction fires
// there. Before this gate the restriction was read at exactly ONE site, the
// `new Atomic<T>(…)` expression, so the type-argument position accepted
// `Atomic<Box<Klass>>` and `Atomic<double>` silently (issue #10986).
//
// The verdict and the diagnostic live HERE so that every spelling that names
// the type — the TYPE position (`Resolver::resolveNamed`) and the `new`
// position (which reaches the same type node) — cannot give different
// answers for the same element type: the #1463 name-list-skew lesson.

#include <string>
#include <string_view>

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"
#include "sema/TypeRef.hpp"
#include "sema/TypeSpelling.hpp"  // spellTypeRefQualified — #10922

namespace bezel::sema {

// Which of the two atomic classes a site names.
enum class AtomicFamily { Atomic, AtomicInteger };

// The verdict on an element type, read at an instantiation site.
enum class AtomicElement {
    Eligible,   // a cell-sized primitive (the integer subset for
                // `AtomicInteger<T>`)
    Ineligible, // anything else — the instantiation is rejected
    Undecided,  // an unresolved generic parameter: the verdict belongs to
                // the instantiation that binds it (§3.6 rule 2)
};

// stdlib §6.4's two diagnostics, with the type ARGUMENT spelled where the
// stdlib's own `T` stands.
//
// fix #10922 (stdlib §6.4, v0.377): "As in §4.19, `T` in the message stands
// for the type argument" — so `Atomic<double>` is reported as "Atomic<double>
// requires a cell-sized primitive type; double is not eligible". The element
// type is spelled by the ONE speller (`spellTypeRefQualified`), so the head
// and the offending argument cannot disagree — the #1463 name-list-skew
// lesson.
//
// The `AtomicInteger<T>` message is NOT quoted by the stdlib (§6.4 states no
// message for it); its wording mirrors §6.4's `AtomicInteger<T>` prose, and
// the same rule applies to it — the ruling of #10922 says so.
inline void reportAtomicElementRejected(SemaContext& ctx, SourceLocation loc,
                                        AtomicFamily family,
                                        const TypeRef* element) {
    const std::string arg = spellTypeRefQualified(element);
    if (family == AtomicFamily::AtomicInteger) {
        // Diagnostic NOT verbatim (§6.4 has none for AtomicInteger);
        // wording mirrors §6.4's AtomicInteger restriction prose.
        ctx.diagnostics().report(
            Severity::Error, loc,
            "AtomicInteger<" + arg +
                "> requires a primitive integer type (byte, sbyte, short, "
                "ushort, int, uint, long, ulong); " + arg +
                " is not eligible. For bool, char, IntPtr, or UIntPtr "
                "atomics, use Atomic<" + arg +
                "> and CompareExchange directly. (stdlib \xC2\xA7""6.4, #647)");
        return;
    }
    ctx.diagnostics().report(
        Severity::Error, loc,
        "Atomic<" + arg + "> requires a cell-sized primitive type; " + arg +
            " is not eligible. For floating-point atomics, use Atomic<int> "
            "with a bit-cast; for record-typed atomics, use a Mutex. "
            "(stdlib \xC2\xA7""6.4, #647)");
}

// stdlib §6.4's two element sets.
//
// ⚠ The NULLABLE bit is NOT read: a nullable primitive is not a cell-sized
// primitive, but `int?` is already refused by the `where T: value` constraint
// (§14.2, the resolver's own `kNullDeclValueConstraints` table), so reading
// it here would only add a SECOND diagnostic for the same mistake. The
// #647 `new Atomic<T>(…)` check this predicate replaces read the primitive
// kind alone, and this one reads it the same way.
inline bool atomicCellSizedPrimitive(PrimitiveType p) {
    switch (p) {
    case PrimitiveType::Bool:
    case PrimitiveType::Char:
    case PrimitiveType::Byte:
    case PrimitiveType::SByte:
    case PrimitiveType::Short:
    case PrimitiveType::UShort:
    case PrimitiveType::Int:
    case PrimitiveType::UInt:
    case PrimitiveType::Long:
    case PrimitiveType::ULong:
        return true;
    default:
        // `float`, `double`, `decimal`, `string` and `Object` are not
        // cell-sized primitives (§6.4 names the twelve above).
        return false;
    }
}

inline bool atomicIntegerPrimitive(PrimitiveType p) {
    switch (p) {
    case PrimitiveType::Byte:
    case PrimitiveType::SByte:
    case PrimitiveType::Short:
    case PrimitiveType::UShort:
    case PrimitiveType::Int:
    case PrimitiveType::UInt:
    case PrimitiveType::Long:
    case PrimitiveType::ULong:
        return true;
    default:
        // `bool`, `char`, `IntPtr` and `UIntPtr` are NOT eligible for
        // `AtomicInteger<T>` (§6.4).
        return false;
    }
}

// The verdict on an element type, read at an instantiation site.
//
// The set is read from the TYPE's own shape — a primitive's keyword, or the
// intrinsic `IntPtr` / `UIntPtr` record (§10.0) — so the answer does not
// depend on any member's resolution and cannot depend on the ORDER of the
// declarations. That is what makes the gate decidable at the SPELLING, and
// it is why the `Atomic<T>` restriction does not need the deferred pass the
// §32.12 `Ptr<T>` pointee gate needs (§32.13's property is a DERIVED one).
inline AtomicElement atomicElementVerdict(const TypeRef* el,
                                           AtomicFamily family) {
    if (!el) return AtomicElement::Undecided;
    switch (el->kind) {
    case TypeRef::Kind::Error:
        // Resolution already failed: suppress the cascade.
        return AtomicElement::Undecided;
    case TypeRef::Kind::Primitive:
        if (family == AtomicFamily::AtomicInteger)
            return atomicIntegerPrimitive(el->primitive)
                       ? AtomicElement::Eligible
                       : AtomicElement::Ineligible;
        return atomicCellSizedPrimitive(el->primitive)
                   ? AtomicElement::Eligible
                   : AtomicElement::Ineligible;
    case TypeRef::Kind::Named: {
        // `IntPtr` and `UIntPtr` are the two intrinsic RECORDS stdlib §10.0
        // admits ("the admitted `IntPtr`/`UIntPtr` are themselves intrinsic
        // records, §10.0 — hence "outside that list", not "records""). They
        // carry no user TypeDecl, so they are read by their name.
        if (!el->declaration && el->astNode && el->astNode->name &&
            !el->astNode->name->parts.empty()) {
            const std::string_view n = el->headName();
            if (family == AtomicFamily::Atomic &&
                (n == "IntPtr" || n == "UIntPtr"))
                return AtomicElement::Eligible;
        }
        // A TYPE PARAMETER: the verdict belongs to the instantiation that
        // binds it (§3.6 rule 2).
        if (el->isResolvedTypeParam()) return AtomicElement::Undecided;
        // Anything else — a user record, an enum, a choice, a class, an
        // interface, `string`, `DateTime`, `Guid`, a nullable of any of them
        // — is outside the list.
        return AtomicElement::Ineligible;
    }
    default:
        // A function type, an inline array, the unit type — none of them is
        // a cell-sized primitive.
        return AtomicElement::Ineligible;
    }
}

}  // namespace bezel::sema
