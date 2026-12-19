#pragma once

// §26.5 rule 2 / §14.5 phase 1 — the BUILT-IN collection-to-interface
// relation, and the simple-name read it needs.
//
// fix #6828 (§14.5 / §2.8.2, v0.359): this table used to be a TU-internal
// `static` pair in sema/ExprTypecheck.cpp, so only sema could read it. The
// §14.5 phase-1 rule — "a constructed parameter type `G<P1, …, Pn>` unifies
// component-wise and invariantly against an argument of the same generic type,
// or against the unique instantiation of `G` that the argument's type
// implements or extends" — is a rule the INFERENCE (sema) and the
// cross-module generic gate (codegen) must apply alike: the gate decides
// whether the imported generic's type parameter is bound to a concrete
// non-`int` type, and it can only answer that from the SAME unification the
// inference used. The house rule is ONE implementation of a rule, so the
// table (and the simple-name read it needs) moves HERE, and both sides
// include this header.

#include <memory>
#include <string_view>
#include <vector>

#include "common/BuiltinRegistry.hpp"  // isBuiltinInterfaceHead / isBuiltinExceptionName / isHeapPointerReferenceBuiltin
#include "sema/DictionaryElem.hpp"  // the DictionaryEntry element
#include "sema/SemaContext.hpp"     // makeTypeRef — the CONTEXT owner
#include "sema/Symbol.hpp"  // isUserDeclaredTypeSym (§26.5 rule 2)
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// §26.5 (#714): extract the simple name from a Named TypeRef — works for
// both user-declared types (via declaration->name) and null-declaration
// builtin types (via astNode->name->parts or importedName).
inline std::string_view namedTypeSimpleName(const TypeRef* ref) {
    if (!ref || ref->kind != TypeRef::Kind::Named) return {};
    if (ref->declaration) return ref->declaration->name;
    if (!ref->importedName.empty()) return ref->importedName;
    // fix #4570 (§27.8, v0.306): a type alias resolves TRANSPARENTLY by
    // copying the underlying TypeRef and then RESTORING astNode to the USE
    // SITE (the alias name `Al`), so the astNode read below answers `Al`
    // rather than the underlying builtin head. TypeRef.hpp names
    // `aliasResolvedHead` as the compensating field carried for exactly this
    // reason and `headName()` as "the ONE read every builtin-collection/
    // wrapper identity check should use instead of astNode->name->parts[0]";
    // this function is such a check and was missing the leg.
    //
    // Measured consequence: `type Al := Array<int>; var x: Al := src;`
    // reached `variantGenericAssignable` with toName="Al" against
    // fromName="Array", matched no ancestor of `Array<int>` under that name,
    // and — because `Array` IS in `builtinBorrowingCollectionFullyModeled` —
    // took that predicate's proof-of-non-conformance REJECT. That
    // contradicts §27.8's "each instantiation of the alias is
    // interchangeable with the corresponding instantiation of the aliased
    // type". Every arity-1 builtin head in the modeled family (`Array`,
    // `Set`, `Stack`, `Queue`, `LinkedList`, `SortedSet`, and the collection
    // interfaces) was unusable through an alias; the arity-2 maps
    // (`Dictionary`, `SortedDictionary`) only APPEARED to work because they
    // sit outside that family and fell through to the conservative accept —
    // they were never alias-transparent either, merely un-rejected.
    //
    // Placed AFTER `declaration` and `importedName` — through an alias copy
    // both already carry the UNDERLYING type's own name, so those legs are
    // already alias-transparent — and BEFORE the astNode read, the only leg
    // the alias restore corrupts. Non-alias refs leave `aliasResolvedHead`
    // empty and are unaffected, and the qualified-name `parts.back()`
    // (last-component) behaviour this function deliberately keeps, unlike
    // `headName()`'s `parts[0]`, is preserved for them.
    if (!ref->aliasResolvedHead.empty()) return ref->aliasResolvedHead;
    if (ref->astNode && ref->astNode->name &&
        !ref->astNode->name->parts.empty())
        return ref->astNode->name->parts.back();
    return {};
}
// hierarchy without requiring real TypeDecl nodes.
//
// The hierarchy (per stdlib §4.1–§4.12):
//   Array<T>      : IList<T>
//   OwningArray<T> : IOwningList<T>
//   FrozenArray<T> : IEnumerable<T>
//   Range<T>       : IEnumerable<T>
//   Set<T>        : ICollection<T>            // mutating borrowing collection
//   LinkedList<T> : ICollection<T>            // mutating borrowing collection
//   Stack<T>      : IReadOnlyCollection<T>    // read-only chain only (v0.165)
//   Queue<T>      : IReadOnlyCollection<T>
//   SortedSet<T>  : IReadOnlyCollection<T>
//   IList<T>      : IReadOnlyList<T>, ICollection<T>
//   IOwningList<T> : IReadOnlyList<T>, IOwningCollection<T>
//   IReadOnlyList<T>       : IReadOnlyCollection<T>
//   ICollection<T>         : IReadOnlyCollection<T>
//   IOwningCollection<T>    : IReadOnlyCollection<T>
//   IReadOnlyCollection<T> : IEnumerable<T>
//   IEnumerable<T>         : (root)
//   Dictionary<K,V>        : ICollection<DictionaryEntry<K,V>>   // §4.8 (arity 2)
//   SortedDictionary<K,V>  : IReadOnlyCollection<DictionaryEntry<K,V>>  // §4.17 (arity 2)
// The concrete borrowing collections above each implement exactly one collection
// interface (transitively closed here to the full read-only chain), so their
// complete generic-interface set is captured — this is what
// builtinBorrowingCollectionFullyModeled relies on to let the top-level variance
// check REJECT a proven non-subtype instead of conservatively accepting (#1851).
// The owning concretes (Owning*) map to IReadOnlyCollection conservatively (their
// owning graph — IOwningEnumerable etc. — is not modeled), so they are NOT
// treated as fully modeled and retain conservative-accept.
//
// fix #10708 (spec §14.2 *Interface conformance* rule 1, §14.1 *Instantiation
// and its site*, stdlib §4.8 / §4.17, v0.361): the ARITY-2 built-in MAPS are
// covered here too — they are the only arity-2 built-in generics the standard
// library declares that LIST a collection interface:
//
//   Dictionary<K,V>       : ICollection<DictionaryEntry<K,V>>
//   SortedDictionary<K,V> : IReadOnlyCollection<DictionaryEntry<K,V>>
//
// (stdlib §4.8: "public class Dictionary<K, V>: ICollection<DictionaryEntry<K,
// V>>"; stdlib §4.17: "public class SortedDictionary<K, V>:
// IReadOnlyCollection<DictionaryEntry<K, V>>"). Their ELEMENT TYPE is the
// CONSTRUCTED `DictionaryEntry<K, V>` — NOT `K` and NOT `V` — and §14.1
// ("An instantiation of a generic declaration is the constructed type ...
// obtained by SUBSTITUTING type arguments for its type parameters") makes the
// reading exact: `Dictionary<int, int>` lists
// `ICollection<DictionaryEntry<int, int>>`, so it conforms to
// `IEnumerable<DictionaryEntry<int, int>>` and to NO other instantiation of
// that head.
//
// The element type is the ONE the three readers share
// (`dictionaryEntryElementTypeOf`, sema/DictionaryElem.hpp — read by the
// entry-shaped member check there, by the `for`-in element inference in
// sema/ForElem.hpp, and by the arity-2 rows HERE, in the one place that
// models the standard library's collection-to-interface relation): a
// declaration-less Named ref whose name is carried in `importedName`, with the
// receiver's own K and V as its type arguments — so §12.9's variance check
// and §5.1's conversion arms see ONE representation of the element type,
// whichever spelling produced it.
//
// fix #10721 (fix #10708, v0.361): the element is built by the ONE shared
// builder (`dictionaryEntryElementTypeOf`, sema/DictionaryElem.hpp) — so all
// three readers see ONE element type — and it is CONTEXT-owned
// (`ctx.makeTypeRef()`: "Returned pointer is stable for the lifetime of the
// context"), NOT owned by the walk's `owned` vector. The arity-2 row's
// element is PUBLISHED: `unifyArgSubst` binds a parameter's type argument to
// it, and that substitution map — and every type built from it — outlives
// this walk, so a walk-local owner left a DANGLING pointer in the map and the
// compiler segfaulted reading it (#10721). The `SemaContext` outlives the
// substitution map (the map lives in an `ExprTC` pass; the context outlives
// the pass), so the published element stays valid for every later reader.
//
// The owning map (`OwningDictionary<K, V>`, stdlib §4.9) is NOT here: it lists
// `IDisposable` alone ("The interface conformance is `IDisposable` only — not
// `IOwningCollection<DictionaryEntry<K, V>>`", stdlib §4.9), so it reaches no
// collection interface at all.
//
// `Counter<K>` (stdlib §4.20) has its OWN row: it is a VIEW of the
// `Dictionary<K, int>` machinery — its head reads `Dictionary` — but it is a
// DIFFERENT type ("`Counter<K>` and `Dictionary<K, int>` share a
// representation, not a type", stdlib §4.20) with its OWN declaration
// (`IEnumerable<DictionaryEntry<K, int>>`, stdlib §4.20), so the §4.8 row
// must not answer for it. fix #10723 added the row: the §4.8 row's element is
// `DictionaryEntry<K, V>` while the counter's is `DictionaryEntry<K, int>`, and
// §14.1 substitutes the receiver's own arguments — so the counter's row
// carries `int` as its count type and the map's carries `V`.
// fix #10723 (spec §7.1, §14.2 *Interface conformance* rule 1, stdlib §4.14,
// v0.362): the NULLABLE form of a type — stdlib §4.14's
// `public class OwningBuffer<T>: IEnumerable<T?>` declares the buffer's
// element at its NULLABLE form, and §7.1 makes `T?` a distinct type from
// `T`.
//
// CONTEXT-owned (`ctx.makeTypeRef()` — "Returned pointer is stable for the
// lifetime of the context"), so the element the table publishes outlives the
// walk that built it (the §14.1 substitution map outlives the walk — the
// #10721 lesson).
//
// The name is suffixed `Ref` so it cannot be confused with `ExprTC's` own
// `nullableFormOf` member (sema/ExprTypecheck_impl.hpp) — a different
// function with a different owner.
inline TypeRef* nullableFormRefOf(SemaContext& ctx, const TypeRef* t) {
    if (!t) return nullptr;
    TypeRef* n = ctx.makeTypeRef();
    *n = *t;  // the copy keeps the element's own shape; only the NULLABILITY
               // differs (§7.1)
    n->nullable = true;
    return n;
}

// fix #10790 (stdlib §4.14, v0.363): is this element type DEFINITELY
// value-typed?
//
// THE RULE. stdlib §4.14 gives `OwningBuffer<T>` TWO presentations, selected
// by T's category: the CLASS-typed one —
//   `public class OwningBuffer<T>: IEnumerable<T?>            // class T only`
// — and the VALUE-typed one —
//   `public class OwningBuffer<T>                              // no IEnumerable conformance`
// — and the section says so in prose: "The two presentations are different
// specializations of the same generic class. The compiler resolves T's
// category at instantiation and emits the appropriate slot semantics."
// So the `IEnumerable<T?>` conformance belongs to the CLASS-typed presentation
// ALONE.
//
// THE ANSWER IS CONSERVATIVE. True only for the shapes that are DEFINITELY
// value types (a non-string primitive, a user record / enum / choice, or a
// STDLIB value record); every other shape (a class, an interface, `string`, a
// built-in head that is not a value record, a type parameter, an unresolved
// name) answers false, so no program the base accepted is newly refused on an
// uncertain read.
//
// ONE IMPLEMENTATION OF THE RULE. The §5 LINQ `Count()` arm
// (`OwningBuffer<T>.Count()` — src/sema/ExprTypecheck_Calls.cpp, #6128) reads
// the SAME predicate, so the §4.14 presentation split cannot be answered two
// ways: the value-typed buffer neither conforms to `IEnumerable` nor admits
// the LINQ operator that needs it.
//
// fix #10820 (stdlib §4.14, v0.363): a STDLIB VALUE RECORD is a value-typed T
// too. stdlib §4.14's value-typed list is "primitives, records, enums, value-
// like and borrow-bearing choices, non-move-only inline arrays" — and the
// standard library declares its own built-in value types as `public record`:
//
//   public record DateTime: IComparable<DateTime>, IEquatable<DateTime>  (§2.5)
//   public record Guid: IComparable<Guid>, IEquatable<Guid>              (§2.6)
//   public record DictionaryEntry<K, V>(Key: K, Value: V)                 (§4.8)
//   public record CancellationToken                                       (§6.1)
//   public record Range<T>: IEnumerable<T>                                (§9.8)
//   public record IntPtr / public record UIntPtr                          (§10.0)
//
// so a `Guid` / `DateTime` / `Range<int>` / `DictionaryEntry<K, V>` element is
// a RECORD and therefore value-typed — and #10790's category test read only
// USER records, so those elements stayed CLASS-typed for §4.14's purposes and
// the buffer kept its `IEnumerable<T?>` conformance.
//
// THE DECLARATION'S RECORD-NESS, NEVER A NAME LIST. Two house models of the
// standard library's own declarations answer here, and no new list is
// written:
//   * `isStdlibValueBuiltinType` (sema/SemaContext.hpp) — the built-ins the
//     standard library declares as `public record`, read from the
//     `isValueBuiltin` flag the compiler mints on their symbol
//     (`builtinClassSym`) or, for the DECLARATION-LESS spelling (#1463), from
//     the same set by name. It covers §2.5's temporal family, §2.6's `Guid`,
//     §6.1's `CancellationToken`, §9.8's `Range`, §10.0's `IntPtr`/`UIntPtr`
//     and the §3.3 / §4.14 / §4.15 span records.
//   * `isPositionalCtorOnlyBuiltinRecord` (common/BuiltinRegistry.hpp) — the
//     registry's OWN authority for "this builtin is a VALUE-shaped record"
//     (the arm-2 positional records: stdlib §4.8's `DictionaryEntry<K, V>`,
//     §31.4's `ExceptionInfo`, §3.3's `ReadOnlyStringSpan`).
// A USER type of the same name is NOT one of them (`isUserDeclaredTypeSym`,
// the #5272 discriminator).
inline bool isDefinitelyValueTypedElement(const TypeRef* el) {
    if (!el) return false;
    if (el->kind == TypeRef::Kind::Primitive)
        return el->primitive != PrimitiveType::String;
    if (el->kind != TypeRef::Kind::Named) return false;
    if (el->declaration) {
        auto k = el->declaration->kind;
        if (k == ast::TypeDeclKind::Record ||
            k == ast::TypeDeclKind::Enum || k == ast::TypeDeclKind::Choice)
            return true;
        // A BUILT-IN value record's synthetic symbol carries
        // `kind == ast::TypeDeclKind::Class` — a deliberate simplification
        // ("They carry kind==Class so that the sema and codegen paths that
        // inspect class-typed member accesses continue to work unchanged",
        // sema/SemaContext.hpp) — so the KIND alone reads a value builtin as a
        // reference type; the RECORD-ness is the `isValueBuiltin` flag.
        return isStdlibValueBuiltinType(el);
    }
    // The DECLARATION-LESS spelling (#1463): the standard library's own
    // declaration model answers for it.
    if (isStdlibValueBuiltinType(el)) return true;
    const std::string_view head = el->headName();
    return !head.empty() && common::isPositionalCtorOnlyBuiltinRecord(head);
}

inline std::vector<const TypeRef*> builtinInterfaceAncestors(
    SemaContext& ctx, std::string_view name,
    const std::vector<TypeRef*>& genericArgs,
    std::vector<std::unique_ptr<TypeRef>>& owned) {
    // Helper to create a synthesised null-declaration Named TypeRef.
    // ifaceName MUST be a string-literal (static lifetime) so the
    // string_view importedName field remains valid indefinitely.
    auto makeBuiltin = [&](std::string_view ifaceName,
                           std::vector<TypeRef*> args) -> TypeRef* {
        auto ref = std::make_unique<TypeRef>();
        ref->kind = TypeRef::Kind::Named;
        ref->declaration = nullptr;
        ref->importedName = ifaceName;  // caller supplies a string literal
        ref->genericArgs = std::move(args);
        TypeRef* raw = ref.get();
        owned.push_back(std::move(ref));
        return raw;
    };
    // Only handle arity-0, arity-1 and arity-2 types with a meaningful
    // interface chain.
    //
    // fix #10723 (spec §14.2 *Interface conformance* rule 1, stdlib §2.14 /
    // §2.15 / §4.4 / §4.20 / §6.5, v0.362): the ARITY-0 built-in CLASSES
    // join the table — `BinarySerializer` / `JsonSerializer` (stdlib §2.15:
    // "public class BinarySerializer: ISerializer"), `BinaryDeserializer` /
    // `JsonDeserializer` (": IDeserializer") and `TaskScope` (stdlib §6.10:
    // "public class TaskScope: IAsyncDisposable") each list a built-in
    // interface, and the table is where the standard library's DECLARED
    // built-in interfaces live. Before this the table answered an EMPTY list
    // for every arity-0 name, so the §14.2 conformance question for such a
    // class had no answer at all.
    if (genericArgs.size() > 2) return {};
    TypeRef* T = genericArgs.empty() ? nullptr : genericArgs[0];
    if (!genericArgs.empty() && !T) return {};
    // Build the transitive ancestor list in breadth-first order (topmost
    // interfaces first so the BFS in extensionTargetMatchesReceiverOrBase
    // encounters them in the most-specific → least-specific direction).
    std::vector<const TypeRef*> ancestors;
    if (genericArgs.size() == 2) {
        // fix #10708 (spec §14.2 *Interface conformance* rule 1, §14.1
        // *Instantiation and its site*, stdlib §4.8 / §4.17, v0.361): the
        // ARITY-2 built-in MAPS. Their element type is the CONSTRUCTED
        // `DictionaryEntry<K, V>` (stdlib §4.8) — NOT `K` and NOT `V` — and
        // §14.1 substitutes the receiver's OWN arguments into it, so
        // `Dictionary<int, int>` lists
        // `ICollection<DictionaryEntry<int, int>>`.
        TypeRef* V = genericArgs[1];
        if (!V) return {};
        // The element type is a DECLARATION-LESS Named ref whose name is
        // carried in `importedName` — the shape `dictionaryEntryElementType`
        // (sema/DictionaryElem.hpp) and the `for`-in element inference
        // (sema/ForElem.hpp) build, so all three readers see ONE element
        // type.
        //
        // fix #10721 (fix #10708, v0.361): the element is built by the ONE
        // shared builder (`dictionaryEntryElementTypeOf` →
        // `ctx.makeTypeRef()`), so it is CONTEXT-owned and NOT owned by the
        // walk's `owned` vector. The arity-2 row's element is PUBLISHED —
        // `unifyArgSubst` binds the parameter's type argument to it and the
        // substitution map outlives this walk — so a walk-local owner left a
        // DANGLING pointer in the map, and the compiler segfaulted reading
        // it. The CONTEXT outlives the map (the map lives in an `ExprTC`
        // pass; the `SemaContext` outlives the pass), so the published ref
        // stays valid for every later reader.
        if (name == "Counter") {
            // fix #10723 (spec §14.2 *Interface conformance* rule 1, §14.1
            // *Instantiation and its site*, stdlib §4.20, v0.362): stdlib
            // §4.20's `Counter<K>` is declared
            // `public class Counter<K>: IEnumerable<DictionaryEntry<K, int>>
            // where K: hashable` — so the interface it lists is `IEnumerable`
            // at the CONSTRUCTED `DictionaryEntry<K, int>`, NOT at `K` and
            // NOT at `int`. §14.1 makes that reading exact ("An
            // instantiation of a generic declaration is the constructed type
            // ... obtained by SUBSTITUTING type arguments for its type
            // parameters"), so `Counter<int>` conforms to
            // `IEnumerable<DictionaryEntry<int, int>>` and to NO other
            // instantiation of that head.
            //
            // The counter's ref carries the `[K, int]` pair the §4.20 view is
            // resolved onto (TypeRef.hpp's `counterView`), so the element is
            // `DictionaryEntry<K, int>` — built by the ONE shared builder
            // (`dictionaryEntryElementTypeOf`, sema/DictionaryElem.hpp), so
            // the §26.5 table, the §12.9 variance check and the §5.1
            // conversion arms all see ONE element type.
            ancestors.push_back(makeBuiltin(
                "IEnumerable", {dictionaryEntryElementTypeOf(ctx, T, V)}));
        } else {
            if (name != "Dictionary" && name != "SortedDictionary") return {};
            TypeRef* entry = dictionaryEntryElementTypeOf(ctx, T, V);
            // stdlib §4.8: `Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>`
            // — the MUTATING borrowing collection, so the read-only chain
            // (ICollection → IReadOnlyCollection → IEnumerable, stdlib §4.1 /
            // §4.12) is reachable transitively.
            // stdlib §4.17: `SortedDictionary<K, V>:
            // IReadOnlyCollection<DictionaryEntry<K, V>>` — the READ-ONLY chain
            // only (no mutating `ICollection`).
            ancestors.push_back(makeBuiltin(
                name == "Dictionary" ? "ICollection" : "IReadOnlyCollection",
                {entry}));
        }
    }
    // Tier 1 parents of the concrete collection types.
    else if (name == "Array")
        ancestors.push_back(makeBuiltin("IList", {T}));
    else if (name == "OwningArray") {
        // fix #10723 (spec §14.2 *Interface conformance* rule 1, stdlib §4.2,
        // v0.362): stdlib §4.2 declares
        // `public class OwningArray<T>: IOwningList<T>, IOwningEnumerable<T>,
        // IOwningCollectionLiteralTarget<OwningArray<T>, T> where T: class` —
        // TWO built-in interfaces, the owning LIST and the owning ENUMERABLE.
        // The row carried only the list, so the §14.2 question at
        // `IOwningEnumerable<T>` had no answer.
        ancestors.push_back(makeBuiltin("IOwningList", {T}));
        ancestors.push_back(makeBuiltin("IOwningEnumerable", {T}));
    } else if (name == "FrozenArray")
        // fix #8103 (§26.5 rule 2, stdlib §4.19, v0.355): `FrozenArray<T>`
        // is declared `public class FrozenArray<T>: IEnumerable<T>`, so
        // `IEnumerable<T>` is its (only) implemented interface.
        ancestors.push_back(makeBuiltin("IEnumerable", {T}));
    else if (name == "Range")
        // fix #8393 (§26.5 rule 2, stdlib §9.8, v0.357): `Range<T>` is
        // declared `public record Range<T>: IEnumerable<T>` (stdlib §9.8),
        // so `IEnumerable<T>` is its (only) implemented interface — the
        // same shape as the #8103 `FrozenArray<T>` row.
        ancestors.push_back(makeBuiltin("IEnumerable", {T}));
    else if (name == "Set" || name == "LinkedList")
        // #1851: Set<T> and LinkedList<T> implement ICollection<T> (mutating
        // borrowing collections, stdlib §4.6/§4.9), not merely
        // IReadOnlyCollection<T>. The read-only chain stays reachable
        // transitively (ICollection → IReadOnlyCollection → IEnumerable).
        ancestors.push_back(makeBuiltin("ICollection", {T}));
    else if (name == "Stack" || name == "OwningStack" ||
             name == "Queue" || name == "OwningQueue" ||
             name == "SortedSet")
        // Stack/Queue/SortedSet conform only to the read-only chain (v0.165,
        // #1354). stdlib §4.13 declares `OwningStack<T>: IReadOnlyCollection<T>`
        // and `OwningQueue<T>: IReadOnlyCollection<T>` — the same read-only
        // chain, so they map here too.
        ancestors.push_back(makeBuiltin("IReadOnlyCollection", {T}));
    else if (name == "OwningSet" || name == "OwningLinkedList")
        // fix #10723 (spec §14.2 *Interface conformance* rule 1, stdlib §4.10 /
        // §4.6, v0.362): stdlib §4.10 declares `public class OwningSet<T>:
        // IOwningCollection<T>` (the head is declared in stdlib §4.2) and
        // stdlib §4.6 declares `public class
        // OwningLinkedList<T>: IOwningCollection<T>` — the OWNING collection
        // head, whose own ancestors carry the read-only chain
        // (`IOwningCollection<T>` → `IReadOnlyCollection<T>` →
        // `IEnumerable<T>`, stdlib §4.1 / §4.12).
        ancestors.push_back(makeBuiltin("IOwningCollection", {T}));
    else if (name == "SharedEventSource")
        // fix #4793 / §6.5 (v0.307): SharedEventSource<T> implements
        // ISharedEvent<T> and ONLY ISharedEvent<T>. Registering the
        // ISharedEvent<T> ancestor admits the legal upcast (the
        // ISharedEvent<S>.Subscribe capture-free signature). The IEvent<S>
        // entry is deliberately OMITTED — §6.5 names it: an upcast would
        // launder the capture-free requirement through IEvent<S>.Subscribe's
        // capture-admitting `scoped` signature. The omission, combined with
        // SharedEventSource's registration in
        // `builtinBorrowingCollectionFullyModeled` below, makes a missing
        // IEvent<S> ancestor a provable non-conformance and the §5.1
        // assignment is REJECTed, rather than the variant search's
        // conservative-accept fallback.
        ancestors.push_back(makeBuiltin("ISharedEvent", {T}));
    else if (name == "OwningBuffer") {
        // fix #10723 (spec §14.2 *Interface conformance* rule 1, stdlib
        // §4.14, v0.362): `public class OwningBuffer<T>: IEnumerable<T?>`
        // (stdlib §4.14) — the element is the NULLABLE form of the buffer's
        // own type parameter (§7.1), so `OwningBuffer<int>` conforms to
        // `IEnumerable<int?>` and to no other instantiation of that head.
        //
        // fix #10790 (spec §14.2 *Interface conformance* rule 1, stdlib §4.14,
        // v0.363): THAT CONFORMANCE IS THE CLASS-TYPED PRESENTATION'S ONLY.
        // stdlib §4.14 declares the buffer TWICE — the class-typed form
        // (`public class OwningBuffer<T>: IEnumerable<T?>            // class
        // T only`) and the value-typed form (`public class OwningBuffer<T>
        //                              // no IEnumerable conformance`) —
        // and the row published `IEnumerable<T?>` for EVERY T, so a
        // VALUE-typed buffer was ADMITTED at an `IEnumerable<int?>` target: a
        // §5.1 conversion the standard library declares does not exist.
        //
        // MEASURED on the base (r30-c1): `using var e: IEnumerable<int?> :=
        // new OwningBuffer<int>(2);` compiled with NO diagnostic, and the
        // program then died with an AddressSanitizer heap-buffer-overflow in
        // the enumerator (`bz$arrenum$f8$Current` — the interface view
        // strides nullable slots over the value-typed buffer's plain slots).
        //
        // The split is read from the ELEMENT's own category
        // (`isDefinitelyValueTypedElement` — the §4.14 presentation split, the
        // same predicate the §5 LINQ `Count()` arm reads), and it is
        // CONSERVATIVE: an element whose category is not DEFINITELY
        // value-typed (a class, an interface, a type parameter, an unresolved
        // name) keeps the conformance, so no program the base accepted is
        // newly refused on an uncertain read.
        if (!isDefinitelyValueTypedElement(T))
            ancestors.push_back(
                makeBuiltin("IEnumerable", {nullableFormRefOf(ctx, T)}));
    } else if (name == "OwningSlotMap") {
        // fix #10723 (spec §14.2 *Interface conformance* rule 1, stdlib
        // §4.21, v0.362): `public class OwningSlotMap<T>: IEnumerable<T>,
        // IOwningEnumerable<T> where T: class` (stdlib §4.21; stdlib §4.13 for
        // the owning head) — TWO listed
        // interfaces, the borrowing one and the owning one.
        ancestors.push_back(makeBuiltin("IEnumerable", {T}));
        ancestors.push_back(makeBuiltin("IOwningEnumerable", {T}));
    } else if (name == "EventSource")
        // fix #10723 (spec §14.2 *Interface conformance* rule 1, stdlib §6.5,
        // v0.362): `public class EventSource<T>: IEvent<T>` (stdlib §6.5) —
        // the producer-side face, and the ONLY interface it lists.
        ancestors.push_back(makeBuiltin("IEvent", {T}));
    else if (name == "AsyncEventSource")
        // fix #10723 (spec §14.2 *Interface conformance* rule 1, stdlib §6.5,
        // v0.362): `public class AsyncEventSource<T>: IAsyncEvent<T>`
        // (stdlib §6.5) — the async sibling of the row above.
        ancestors.push_back(makeBuiltin("IAsyncEvent", {T}));
    else if (name == "BinarySerializer" || name == "JsonSerializer")
        // fix #10723 (spec §14.2 *Interface conformance* rule 1, stdlib §2.15,
        // v0.362): `public class BinarySerializer: ISerializer` and
        // `public class JsonSerializer: ISerializer` (stdlib §2.15) — the
        // two CONCRETE handles of the §2.14 agent surface. The ARITY-0 class
        // declares a NON-generic interface, so the ancestor carries no type
        // argument.
        ancestors.push_back(makeBuiltin("ISerializer", {}));
    else if (name == "BinaryDeserializer" || name == "JsonDeserializer")
        // fix #10723 (spec §14.2 *Interface conformance* rule 1, stdlib §2.15,
        // v0.362): `public class BinaryDeserializer: IDeserializer` and
        // `public class JsonDeserializer: IDeserializer` (stdlib §2.15).
        ancestors.push_back(makeBuiltin("IDeserializer", {}));
    else if (name == "TaskScope")
        // fix #10723 (spec §14.2 *Interface conformance* rule 1, stdlib §6.10,
        // v0.362): `public class TaskScope: IAsyncDisposable` (stdlib §6.10) —
        // the structured-concurrency nursery, the one built-in class that
        // lists the ASYNCHRONOUS disposal interface.
        ancestors.push_back(makeBuiltin("IAsyncDisposable", {}));
    else if (name == "IList")
        ancestors.push_back(makeBuiltin("IReadOnlyList", {T})),
        ancestors.push_back(makeBuiltin("ICollection", {T}));
    else if (name == "IOwningList")
        ancestors.push_back(makeBuiltin("IReadOnlyList", {T})),
        ancestors.push_back(makeBuiltin("IOwningCollection", {T}));
    else if (name == "ICollection")
        ancestors.push_back(makeBuiltin("IReadOnlyCollection", {T}));
    else if (name == "IOwningCollection")
        ancestors.push_back(makeBuiltin("IReadOnlyCollection", {T}));
    else if (name == "IReadOnlyList")
        ancestors.push_back(makeBuiltin("IReadOnlyCollection", {T}));
    else if (name == "IReadOnlyCollection")
        ancestors.push_back(makeBuiltin("IEnumerable", {T}));
    // For a name we don't recognise at this level, return empty (no hierarchy
    // known) — this is conservative: no false-positive extension matches.
    if (ancestors.empty()) return {};
    // Recursively expand each ancestor's own ancestors so the returned list is
    // the full transitive closure.
    std::vector<const TypeRef*> result;
    std::vector<std::unique_ptr<TypeRef>> scratch;
    std::vector<const TypeRef*> frontier(ancestors.begin(), ancestors.end());
    std::size_t fi = 0;
    while (fi < frontier.size()) {
        const TypeRef* anc = frontier[fi++];
        result.push_back(anc);
        if (anc->kind == TypeRef::Kind::Named && !anc->importedName.empty()) {
            std::vector<std::unique_ptr<TypeRef>> childOwned;
            auto children = builtinInterfaceAncestors(
                ctx, anc->importedName, anc->genericArgs, childOwned);
            for (auto& u : childOwned) owned.push_back(std::move(u));
            for (const TypeRef* c : children) frontier.push_back(c);
        }
    }
    return result;
}

// §26.5 (#714): convenience wrapper — same as above but derives name and args
// from the receiver TypeRef directly (must be a null-decl Named builtin).
inline std::vector<const TypeRef*> builtinInterfaceAncestorsOf(
    SemaContext& ctx, const TypeRef* recv,
    std::vector<std::unique_ptr<TypeRef>>& owned) {
    if (!recv || recv->kind != TypeRef::Kind::Named) return {};
    // fix #8103 (§26.5 rule 2, v0.355): the `builtinClassSym` stub a static
    // factory or built-in call result carries (`FrozenArray<int>.From(a)`)
    // is the same built-in type as the declaration-less annotation shape.
    if (recv->declaration && isUserDeclaredTypeSym(recv->declaration))
        return {};
    // fix #10708 (spec §14.2 *Interface conformance* rule 1, §14.1, stdlib
    // §4.8 / §4.20, v0.361): `Counter<K>` is a VIEW of the `Dictionary<K, int>`
    // machinery — its head reads `Dictionary` — but it is a DIFFERENT type
    // ("`Counter<K>` and `Dictionary<K, int>` share a representation, not a
    // type", stdlib §4.20) with its OWN declaration
    // (`IEnumerable<DictionaryEntry<K, int>>`, stdlib §4.20). So the §4.8
    // `Dictionary<K, V>` row must not answer for it: the map's element type
    // is `DictionaryEntry<K, V>` while the counter's is
    // `DictionaryEntry<K, int>`, and §14.1 substitutes the receiver's own
    // arguments.
    //
    // fix #10723 (spec §14.2 *Interface conformance* rule 1, §14.1, stdlib
    // §4.20, v0.362): the counter now has its OWN row — the `Counter<K>` row
    // of the table, read under the counter's OWN name and its `[K, int]`
    // argument pair (the pair the §4.20 view is resolved onto — TypeRef.hpp's
    // `counterView`), so the answer is `IEnumerable<DictionaryEntry<K, int>>`
    // and NOT the map's `ICollection<DictionaryEntry<K, int>>`. Before this
    // the counter's ref was EXCLUDED from the walk entirely, so the §14.2
    // conformance question for a `Counter<K>` source had no answer at all and
    // `var e: IEnumerable<int> := new Counter<int>();` was ADMITTED — the
    // program then SEGFAULTED (exit 139) on the first member call through the
    // interface (issue #10723).
    if (recv->counterView) {
        if (recv->genericArgs.size() != 2) return {};
        return builtinInterfaceAncestors(ctx, "Counter",
            const_cast<std::vector<TypeRef*>&>(recv->genericArgs), owned);
    }
    std::string_view name = namedTypeSimpleName(recv);
    if (name.empty()) return {};
    return builtinInterfaceAncestors(ctx, name,
        const_cast<std::vector<TypeRef*>&>(recv->genericArgs), owned);
}

// fix #10723 (spec §14.2 *Interface conformance* rule 1, stdlib §2.10 / §2.14
// / §2.15 / §4.x / §6.5 / §31.4, v0.362): is this a BUILT-IN CLASS whose
// §14.2 rule-1 conformance set the table above captures COMPLETELY?
//
// WHY A SECOND PREDICATE. The table above answers an EMPTY list for a name it
// does not model, and an empty list is ALSO the answer for a class that IS
// modelled and declares NO built-in interface (`StringBuilder` — stdlib §3:
// "public class StringBuilder", no inheritance clause). The two need
// DIFFERENT verdicts: the first is a DEFERRAL (the question is not this
// table's), the second is a DECIDED "does not conform" (a refusal) — and a
// refusal needs a DECIDED answer, never a guess.
//
// THE SET. Every built-in CLASS the compiler knows, each read off the
// standard library's OWN declaration — the ones whose declaration lists a
// built-in interface are in the table above, and the ones whose declaration
// lists NONE are here with an empty interface set.
//
//   * the §31.4 EXCEPTION family (`Exception`, `IOException`, …) — a built-in
//     class that lists no built-in interface head (stdlib §2.17 / §6.1 list
//     `IFailure`, a SYNTHESIZED interface that carries a TypeSymbol, so the
//     declaration-keyed path reads it, not this table);
//   * the §4 / §6 / §30 built-in CLASSES the heap-pointer table carries —
//     `StringBuilder` (§3), `Random` (§2.8), `Stopwatch` (§8.1),
//     `Task` / `OwningTask` (§6.7), `Mutex` / `Lock` / `Semaphore` /
//     `SemaphoreToken` (§6.2 / §6.3), `EventSource<T>` / `AsyncEventSource<T>`
//     (§6.5), `Shared<T>` / `Weak<T>` (§2.16), `Channel<T>` /
//     `ChannelSender<T>` (§6.9), `Atomic<T>` / `AtomicInteger<T>` (§6.4), the
//     four §2.15 serializer handles, and the §4 collection classes;
//   * the built-in classes the heap table does NOT carry — `Counter<K>`
//     (§4.20), `OwningSlotMap<T>` (§4.21), `DrainedEntry<K, V>` (§4.9),
//     `ScopeGuard` (§2.21), `FrameBuffer`, `Stream` (§7.1), `TextReader` /
//     `TextWriter` (§7.4), `Encoding` (§3.2).
//
// The `Owning*` families are here too: stdlib §4.2 / §4.9 / §4.10 declare
// their OWN interfaces (`OwningArray<T>: IOwningList<T>, IOwningEnumerable<T>`,
// `OwningSet<T>: IOwningCollection<T>`, `OwningLinkedList<T>:
// IOwningCollection<T>`), and the table's rows carry exactly those.
//
// NOT here: the built-in INTERFACE heads (a §14.2 rule-3 question, decided
// elsewhere), the stdlib VALUE builtins (records — §9.7 rules them, and the
// predicate's own value-builtin arm reads them), and `IOrderedEnumerable`
// (stdlib §5's interface, outside the compiler's interface-head table).
inline bool builtinClassConformanceFullyModelled(const TypeRef* t) {
    if (!t || t->kind != TypeRef::Kind::Named) return false;
    // A USER type is not a built-in class: §14.2 rule 1 reads its OWN
    // declaration (the inheritance clause), and the user-declared arm of the
    // §14.2 predicate reads that.
    if (t->declaration) return false;
    if (t->isResolvedTypeParam()) return false;
    // A STDLIB VALUE BUILTIN — a RECORD the standard library declares
    // (stdlib §2.5 / §2.6 / §6.1 / §9.8 / §10.0 / §4.14–§4.15) — is not a
    // class: §9.7 rules that a record cannot implement `IDisposable`, and the
    // predicate's own stdlib-value-builtin arm answers it (its own §14.2
    // rule-2 reading). So the answer for it is never this table's.
    if (isStdlibValueBuiltinType(t)) return false;
    const std::string_view name = namedTypeSimpleName(t);
    if (name.empty()) return false;
    // The built-in INTERFACE heads — a §14.2 rule-3 question (an interface
    // conforms through its EXTENSION chain), decided elsewhere. `IOrderedEnumerable`
    // (stdlib §5) is declaration-less too but is not one of the compiler's
    // interface-head names, so it is excluded by name; `IFailure` (stdlib
    // §31.4) is a SYNTHESIZED interface that carries a TypeSymbol, so the
    // declaration-keyed path reads it.
    if (common::isBuiltinInterfaceHead(name)) return false;
    if (name == "IOrderedEnumerable") return false;
    if (name == "IFailure") return false;
    if (common::isBuiltinExceptionName(name)) return true;
    if (common::isHeapPointerReferenceBuiltin(name)) return true;
    // fix #10723 (fix-forward, spec §14.2 *Interface conformance* rule 1, §5.1,
    // stdlib §10.1 / §10.2 / §10.3, v0.362): the three FFI-BOUNDARY BUFFER
    // classes — `CString`, `WString`, `RawBytes`.
    //
    // stdlib §10.1 declares `public class CString` — NO inheritance clause, so
    // §14.2 rule 1 has nothing to read and the class lists NO interface;
    // stdlib §10.2 declares `public class WString` the same way; stdlib §10.3
    // declares `public class RawBytes` the same way. So each conforms to
    // NOTHING but `IDisposable` (§28.2's implicit grant, which stdlib §2.10
    // states as one: "Every class implicitly implements `IDisposable`").
    //
    // The compiler KNOWS all three (`kFfiBufferBuiltins`,
    // src/common/BuiltinRegistry.cpp — "the FFI-boundary BUFFER classes",
    // stdlib §10.1–§10.3), but they are NOT in the heap-pointer table (their
    // rep is an imported-only FFI pointer), so before this row they fell
    // through to the DEFER: the §14.2 question was never DECIDED for them, a
    // deferral refuses nothing, and the §5.1 conversion was ADMITTED with no
    // diagnostic.
    //
    // MEASURED (both arms, the base included): `var c: CString :=
    // CString.From("abc"); var x: IEnumerable<int> := c;` compiled with NO
    // diagnostic and the program then SEGFAULTED (exit 139, core dumped) on
    // the first member call through the interface — the issue's own harm, at
    // the issue's own shape.
    if (name == "CString" || name == "WString" || name == "RawBytes")
        return true;
    return name == "Counter" || name == "OwningSlotMap" ||
           name == "DrainedEntry" || name == "ScopeGuard" ||
           name == "FrameBuffer" || name == "Stream" ||
           name == "TextReader" || name == "TextWriter" ||
           name == "Encoding";
}
}  // namespace bezel::sema
