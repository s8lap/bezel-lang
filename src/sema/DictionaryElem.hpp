#pragma once

// stdlib §4.8 (v0.361): the ELEMENT type of a `Dictionary<K, V>` — the
// `DictionaryEntry<K, V>` its `ICollection<DictionaryEntry<K, V>>` conformance
// makes its element.
//
// stdlib §4.8 declares
//
//   public class Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>
//     public method Add(key: K, value: V);
//     public method Contains(key: K): bool;
//     public method Remove(key: K): bool;
//   end Dictionary;
//
// so the receiver has TWO surfaces at ONE argument count: the class's own
// KEYED members (`Contains(key: K)` / `Remove(key: K)` — the KEY) and the
// elided `ICollection<DictionaryEntry<K, V>>` members (`Add(item)` /
// `Contains(item)` / `Remove(item)` — the ELEMENT TYPE, reachable per
// stdlib §1's elision rule). `Add` (§4.8) has NO keyed one-argument form: stdlib
// §4.8 declares `Add(key: K, value: V)` — TWO parameters.
//
// WHY THIS IS SHARED. Two sema sites ask the SAME question — "what is the
// parameter type of the ENTRY-shaped `Dictionary` members?" — and must answer
// it identically:
//
//   * `ExprTypecheck_Calls.cpp`'s `checkBuiltinCollectionCallArgs` — the CALL
//     spelling (`d.Contains(e)` / `d.Remove(e)` / `d.Add(e)`);
//   * `ExprTypecheck_Exprs.cpp`'s `in` operator arm — the OPERATOR spelling
//     (`e in d`), which spec §17.5 makes the SAME call ("`x in collection`
//     evaluates to `true` if `collection.Contains(x)` is true … the left
//     operand is admitted exactly when it is admissible as that call's
//     argument").
//
// Spelling the element type twice is how those two drift — and they DID:
// #10045 taught the CALL path to require the entry's type arguments to match
// the receiver's K and V, and #10023 taught the OPERATOR path the same rule,
// but both typed the position against the KEY and exempted the entry from
// §5.1's record→PRIMITIVE row only. When the KEY is itself a RECORD — a
// `Dictionary<DictionaryEntry<K2, V2>, V>`, whose K is an entry type — the
// record source reaches §5.1's record→OTHER-RECORD row instead, and the
// exemption does not cover it: the TRUE entry form was REFUSED (issue
// #10196). So the element type is built HERE, once, and both sites read it.

#include "sema/SemaContext.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// The `DictionaryEntry<K, V>` ELEMENT type of a `Dictionary<K, V>` (stdlib
// §4.8) or of a `SortedDictionary<K, V>` (stdlib §4.17) — the ONE construction
// every reader uses, so the §26.5 builtin-interface table
// (sema/BuiltinInterfaceAncestors.hpp), the receiver-based check below and the
// `for`-in element inference (sema/ForElem.hpp) all see ONE element type.
//
// The ref is CONTEXT-owned (`makeTypeRef` — "Returned pointer is stable for
// the lifetime of the context"): the §26.5 table's copy is PUBLISHED into a
// type-argument substitution map whose values outlive the walk that built it
// (fix #10708 / #10721), so a walk-local owner left a dangling pointer in
// that map and the compiler crashed reading it (#10721).
inline TypeRef* dictionaryEntryElementTypeOf(SemaContext& ctx, TypeRef* k,
                                             TypeRef* v) {
    TypeRef* elem = ctx.makeTypeRef();
    elem->kind = TypeRef::Kind::Named;
    elem->declaration = nullptr;
    elem->astNode = nullptr;
    elem->importedName = "DictionaryEntry";
    elem->genericArgs.push_back(k);  // K
    elem->genericArgs.push_back(v);  // V
    return elem;
}

// The `DictionaryEntry<K, V>` ELEMENT type of a `Dictionary<K, V>` receiver,
// or nullptr when `rt` is not one.
//
// The receiver's OWN element type — the parameter of the entry-shaped
// `ICollection<DictionaryEntry<K, V>>` members stdlib §4.8 declares — NOT the
// KEY `K`. The two can never coincide (`K` cannot be `DictionaryEntry<K, V>`:
// that is an infinitely recursive instantiation), so a caller that knows which
// form it is checking can decide by the operand's own identity.
//
// The synthesized TypeRef has the same SHAPE as the one the `for`-in element
// inference builds (`sema/ForElem.hpp`): a declaration-less Named ref whose
// name is carried in `importedName`, with the receiver's own K and V as its
// type arguments — so §12.9's variance check and §5.1's conversion arms see
// ONE representation of the element type, whichever spelling produced it.
inline TypeRef* dictionaryEntryElementType(SemaContext& ctx, TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named) return nullptr;
    if (rt->declaration) return nullptr;  // a user type, not the builtin
    // stdlib §4.20's `Counter<K>` VIEW is resolved onto the `Dictionary<K, int>`
    // it is lowered onto, so its head reads `Dictionary` — but it declares NO
    // entry form (stdlib §4.20 declares `Contains(key: K)` / `Remove(key: K)`
    // and nothing else that takes an argument), so it has no element type of
    // this shape.
    if (rt->counterView) return nullptr;
    if (rt->headName() != "Dictionary") return nullptr;
    if (rt->genericArgs.size() < 2) return nullptr;
    if (!rt->genericArgs[0] || !rt->genericArgs[1]) return nullptr;
    return dictionaryEntryElementTypeOf(ctx, rt->genericArgs[0],
                                        rt->genericArgs[1]);
}

}  // namespace bezel::sema
