#pragma once

// stdlib §3.3 / §4.14 / §4.15 (v0.355): the SPAN VIEW family — the value
// types that view a borrowed range of a string, an `Array<T>` or an
// `OwningBuffer<T>`:
//
//   * `ReadOnlyStringSpan` (stdlib §3.3) — a view over a `string`;
//   * `Span<T>` / `ReadOnlySpan<T>` (stdlib §4.14) — a view over an
//     `OwningBuffer<T>`;
//   * `ArraySpan<T>` / `ReadOnlyArraySpan<T>` (stdlib §4.15) — a view over an
//     `Array<T>`.
//
// WHY THIS PREDICATE IS SHARED. The five heads are ONE family in every place
// that matters:
//
//   * they all lower to the SAME `{ptr source, i32 start, i32 length}` value
//     struct (codegen's `arraySpanStructType`), so a lowering that reads a
//     span's fields reads one shape;
//   * a NULLABLE one of them is a nullable VALUE type: it lowers to the
//     tagged `{i8 hasValue; {ptr,i32,i32}}` carrier
//     (codegen's `isNullableValueStructBuiltinTy` / `nullableValueStructTy`),
//     so a §7.4-narrowed read of one reaches codegen as the CARRIER while
//     every span consumer wants the PAYLOAD; and
//   * §7.4's member-access gate and §7.4's indexer gate are the two places
//     that admit a narrowed nullable receiver, and both must recognise the
//     family to publish that read (fix #8211).
//
// Spelling the family twice — once per gate — is how the two gates would
// drift apart, so the head test lives HERE.
//
// NOT IN SCOPE. `IReadOnlySpan<T>` (stdlib §4.16) is the INTERFACE over the
// concrete span views, not a value struct: it is a reference type, so it
// carries no carrier and has no payload to unwrap.

#include <string_view>

#include "sema/TypeRef.hpp"

namespace bezel::sema {

// The five span-view head names (stdlib §3.3 / §4.14 / §4.15).
inline bool isSpanFamilyHead(std::string_view head) {
    return head == "Span" || head == "ReadOnlySpan" ||
           head == "ArraySpan" || head == "ReadOnlyArraySpan" ||
           head == "ReadOnlyStringSpan";
}

// Is `rt` one of the span views? Reads the head the way every builtin
// identity check in this compiler reads it (TypeRef::headName — the
// alias-transparent read, §27.8), plus the builtin-stub declaration name for
// the shape that carries a TypeSymbol.
inline bool isSpanFamilyTypeRef(const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named) return false;
    if (rt->declaration) return isSpanFamilyHead(rt->declaration->name);
    return isSpanFamilyHead(rt->headName());
}

// ── The compiler-INTRINSIC span RECORDS (stdlib §3.3 / §4.14 / §4.15) ─────
//
// The five span heads above are RECORDS in the stdlib:
//
//   public record Span<T>(Buffer: OwningBuffer<T>, Start: int, Length: int)
//   public record ReadOnlySpan<T>(Buffer: OwningBuffer<T>, Start: int, Length: int)
//   public record ArraySpan<T>(Source: Array<T>, Start: int, Length: int)
//   public record ReadOnlyArraySpan<T>(Source: Array<T>, Start: int, Length: int)
//   public record ReadOnlyStringSpan(Source: string, Start: int, Length: int)
//
// but the compiler models them WITHOUT a user TypeDecl: each resolves to a
// declaration-less Named TypeRef ("a null declaration (no user TypeDecl)" —
// TypeResolution_Names.cpp, the §4.14-§4.15 arm) and lowers to the shared
// `{ptr source, i32 start, i32 length}` value struct.  So every piece of
// record machinery that keys on `declaration` — the §9.5 `with` copy among
// them — cannot see them, and `isIntrinsicSpanRecord` is the ONE read that
// recognises them.
//
// A USER's own `record Span<T>` is a DIFFERENT record (it carries a TypeDecl
// and keeps the ordinary record path), so this predicate deliberately
// requires a null declaration.
//
// THE SLOT NUMBERS below are the field indices of the shared span struct:
// 0 = the source component, 1 = `Start`, 2 = `Length` — the same indices the
// span member reads use (codegen's `arraySpanStructType()` layout).

// Is `rt` one of the compiler-INTRINSIC span records?
inline bool isIntrinsicSpanRecord(const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named) return false;
    if (rt->declaration) return false;  // a USER record named `Span` is not this
    return isSpanFamilyHead(rt->headName());
}

// The DECLARED component NAME of slot `slot` of the intrinsic span record
// `head`; empty when `head` is not a span-record head.
inline std::string_view intrinsicSpanComponentName(std::string_view head,
                                                   int slot) {
    if (!isSpanFamilyHead(head)) return {};
    if (slot == 0)
        return (head == "Span" || head == "ReadOnlySpan") ? "Buffer" : "Source";
    if (slot == 1) return "Start";
    if (slot == 2) return "Length";
    return {};
}

// The slot of the DECLARED component `name` of the intrinsic span record
// `head`; -1 when the record declares no such component.
inline int intrinsicSpanComponentSlot(std::string_view head,
                                      std::string_view name) {
    for (int slot = 0; slot < 3; ++slot)
        if (intrinsicSpanComponentName(head, slot) == name) return slot;
    return -1;
}

}  // namespace bezel::sema
