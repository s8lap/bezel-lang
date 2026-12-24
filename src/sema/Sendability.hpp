#pragma once

// §30.14 / §3.6 (#600, #2050): the sendability derived-type property.
//
// A type is *sendable* when a value of it may cross an execution-domain
// boundary — as a `Domain.Spawn` argument or result, or as a `Channel<T>`
// element. The rule is structural: value types are sendable iff they are
// not borrow-bearing and not move-only; `string` is sendable; function
// values are never sendable; class types are sendable iff they are
// "transfer-closed" (sealed, with every reachable field either a sendable
// value, a `string`, or an `owned` reference to a sendable class). The
// full §30.14 table — including the compiler-known standard-library
// overrides (Mutex/Semaphore/Atomic/Channel/FrozenArray/Shared<T> of a
// synchronized payload, etc.) — is implemented in Sendability.cpp.
//
// This header exposes the computation as a free function so that BOTH
// the expression type-checker (the `ExprTC` worker — call-site checks at
// `Domain.Spawn` / `new Channel<T>()` / `new ChannelSender<T>()`) and
// the type resolver (the `Resolver` worker — `where T: sendable` derived-
// property constraint satisfaction at the instantiation site, §14.2
// "Derived-property constraints", v0.201) consult ONE implementation of
// §30.14. The constraint "adds no second definition of the property"
// (§14.2): both routes feed the same computation.
//
// The recursion through a class's own fields is coinductive and stays inside
// the implementation: one call asks one question and keeps nothing after it.

#include <optional>
#include <string>

#include "sema/SemaContext.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// §30.14 sendability computation: does `rt` satisfy the §30.14 sendable-type
// table?
bool isSendableType(const TypeRef* rt, SemaContext& ctx);

// #5305 / §30.14 (v0.313) / §30.15: the AGGREGATE channel-element set.
//
// A `Channel<T>` item rides one ptr-sized word (§30.15's `void*` cell). A
// scalar value type (primitive, enum, `double`, `char`) rides it directly; an
// AGGREGATE value type — one whose §2.8.3 lowering is an LLVM struct or array,
// which is every sendable value type with no ≤64-bit encoding — has no such
// encoding, so the compiler carries it as a POINTER to a fresh heap cell
// holding a copy of the value — §30.14's value-type bullet verbatim:
// "A sendable value crosses as a copy". The set is declared HERE, once, so
// that every site
// which must agree on it by construction does. All of them are codegen, and
// all of them are keyed on this predicate rather than on the lowered LLVM
// type, so the ENCODER and each DECODER cannot drift:
//
//   - the item-word codec `encodeChannelItemWord` / `decodeChannelItemWord`
//     (LlvmBackend_Calls3.cpp) — `Send`, `SendAsync`, `TryReceive`;
//   - `drainedAggregateItemTy` (LlvmBackend_Async.cpp) — the
//     `await for … in ch.ReceiveAll()` loop variable;
//   - the `new Channel<T>()` element disposer and cell size
//     (LlvmBackend_Exprs2.cpp) — an item still buffered at disposal is a CELL,
//     so the disposer releases the strings the cell holds and frees the cell;
//     the size lets the runtime complete a `Receive()` task with the item.
//
// The members (a sendable record, a choice — §35.12 v0.313 for the latter —
// an inline array `[N]T` §15.1, the `decimal` primitive §4.4, and the
// nullable VALUE forms of each, which §7.11 lowers to a tagged
// `{i8 hasValue; T}` struct) are enumerated with their per-member evidence in
// the definition, Sendability.cpp.
//
// The struct-lowering stdlib records (`Guid`, `Range<T>`, …) are members too
// (#10002). The set is keyed on the type, never on its lowering, so that the
// two halves of the codec cannot disagree.
bool isAggregateChannelElement(const TypeRef* rt);

// §14.2 (v0.201 sharpened §3.6 rule 4, #2059): given a type that has just
// FAILED the §30.14 sendability check, walk its structure to identify the
// FIRST structural reason for failure and return a component-path fragment
// naming the offending field/element + the failing §30.14 rule, shaped to
// APPEND to the existing flat constraint-failure diagnostic, e.g.
//   ": field `f` of type `Open` is not owned (§30.14 rule 3)"
//   ": element type `Open` is not sendable (§30.14 value-type rule)"
//   ": class is neither `sealed` nor `closed` (§30.14 rule 1)"
//
// Returns empty when the walk is ambiguous (generic-parameter reference,
// stdlib compiler-known override, function-typed value at the root, an
// unresolved / Error TypeRef, or any other verdict the structural walk
// cannot confidently pin to a single field-or-element chain) — callers
// then keep the existing flat message rather than over-promising detail.
// The depth-bounded walk terminates at a non-recursing leaf (typically
// the first field whose own type is non-sendable for a non-structural
// reason; nested sealed-class chains recurse one level deep).
//
// Used by BOTH constraint-check sites — the type-instantiation site
// (Resolver::checkOneConstraint in TypeResolution_Checks.cpp) and the
// method-call site (checkMethodGenericConstraints in
// ExprTypecheck_Calls.cpp) — per the #2059 deferral-from-#2050 note:
// "the component-path machinery is shared by both check sites".
std::string sendableFailureComponentPath(const TypeRef* rt, SemaContext& ctx);

// fix #10137 (stdlib §6.8, v0.361): a BUILT-IN class or interface in the
// declaration-less shape of a TYPE position (no user `TypeSymbol`): `Mutex`,
// `Array<T>`, `Shared<T>`, `StringBuilder`, ... — not `string`, not `Type`,
// not a stdlib value record, not a type parameter. `Domain.Spawn`'s plain
// argument and result rows refuse it (only an `owned` row admits a class).
bool isDeclarationlessBuiltinClassType(const TypeRef* rt);

// stdlib §6.8: does a value of this type take `Domain.Spawn`'s `owned` rows —
// is it a class, declared or built in? A record of the standard library is
// not, though the kind of its compiler-made symbol reads `Class` (#8591).
bool crossesDomainAsClass(const TypeRef* rt);

// §37.8's runtime-managed set in the shape a BUILT-IN takes in a TYPE
// position: `Type` — the interned, immutable type-identity token. §30.14:
// "`string` and `Type` are sendable"; §9.7 / §35.4: a field or a choice
// payload of that type carries no borrow and is classification-neutral.
//
// The one classification that §30.14 (sendable) and §35.4 (a choice payload
// that carries a borrow, #11151) both read, and it is shape-independent: the
// local spelling of the token and the imported one answer alike.
bool isRuntimeManagedBuiltinReference(const TypeRef* rt);

// Is `rt` a RECORD the standard library declares (`DateTime`, `Range<T>`,
// `Ptr<T>`, `DictionaryEntry<K, V>`, a span view, …)? §30.14's value-type rule
// classifies it; `isSendableType` gives the answer. Wider than
// `isStdlibValueBuiltinType`, whose other readers still take `Ptr<T>`,
// `DictionaryEntry<K, V>` and `ExceptionInfo` for classes.
bool isStdlibValueType(const TypeRef* rt);

// §9.7 / §27.1.1 (v0.376): is a value of this type a REFERENCE a callee
// LENDS — a class or an interface, declared or built in? The §9.7 rule that
// makes a record borrow-bearing ("a field or an element whose type is a
// class or an interface") reads the same fact, so the answer is the ONE
// answer: `isBorrowedReferenceComponent` in Sendability.cpp.
//
// A slot of such a type LENDS its storage (K6.3: "calls mint, storage
// lends" — a call whose declared return type is NOT mint-announcing lends
// what it returns). A value-typed slot (a record, an enum, a choice, a
// primitive, a stdlib value builtin) holds the value itself and neither
// mints nor lends, so §27.1.1's mint/lend boundary does not reach it.
bool isLendingReferenceType(const TypeRef* rt);

// What the components of such a record hold, or none for any other type. The
// one classification that §30.14 (sendable) and §35.4 (a choice payload that
// carries a borrow, #11090) both read.
enum class StdlibValueHolds {
    Copies,         // primitives, enums and `string` only: sendable
    TypeArguments,  // its type arguments are its components
    Borrow,         // a reference to a class: borrow-bearing (§9.7)
};
std::optional<StdlibValueHolds> stdlibValueHolds(const TypeRef* rt);

}  // namespace bezel::sema
