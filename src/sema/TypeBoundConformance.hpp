#pragma once

// §14.2 (v0.361) *Interface conformance* / *Constraints* — the two
// BOUND-ADHERENCE predicates the type NAMING site and the type-argument CALL
// site must agree on, so that a type argument is judged the SAME way wherever
// it is supplied.
//
// WHY THIS IS ITS OWN HEADER. Both predicates answer a question about a §14.2
// CONSTRAINT, and both are read by two different translation units
// (src/sema/TypeResolution_Checks.cpp — the naming site — and
// src/sema/ExprTypecheck_Calls.cpp — the call site). They are declared HERE
// rather than in `sema/TypeResolution.hpp` for a build-cost reason that is
// part of the house rules: `sema/TypeResolution.hpp` is on the include path
// of EVERY test translation unit (through `driver/Driver.hpp`), so editing it
// changes the ccache key of all ~2,000 test TUs at once and turns a test
// binary that builds from cache in under a minute (MEASURED on r44-w04:
// 1062 sema test objects in 47 s) into one that recompiles every object from
// scratch (MEASURED on this lane: 5 objects/minute, ~2 hours). A predicate
// that no test TU includes does not pay that.
//
// The definitions live in src/sema/TypeResolution_Checks.cpp.

#include "sema/SemaContext.hpp"  // SemaContext — the CONTEXT owner
#include "sema/Symbol.hpp"  // TypeSymbol, isUserDeclaredTypeSym
#include "sema/TypeRef.hpp"  // TypeRef

namespace bezel::sema {

// fix #10069 / #10125 (§14.2 *Interface conformance*, v0.361): is this bound's
// symbol a USER-declared type — a class, interface, record, enum or choice the
// user wrote — as opposed to a synthesized BUILT-IN interface?
//
// `isUserDeclaredTypeSym` (Symbol.hpp) answers "is this a user type symbol at
// all", and that answer is TRUE for the synthesized built-in interfaces too:
// `SemaContext::builtinInterfaceSym` mints them with a synthesized
// `ast::TypeDecl` and a `moduleName` ("System"), so `IComparable<T>` — the
// bound a stdlib value builtin conforms to BY ITS STDLIB DECLARATION (§14.2
// rule 5) — would read as a user bound, and a built-in argument against it
// would be refused. The `isSynthesizedBuiltinInterface` flag is the house
// discriminator for exactly that distinction.
//
// Exposed as a free function (it was file-static in TypeResolution_Checks.cpp
// under #10069) so the CALL site — `ExprTC::typeCall`'s method-generic
// constraint check — reads the SAME answer as the naming site and the two
// cannot drift.
bool isUserDeclaredBoundSym(const TypeSymbol* ts);

// fix #10069 / #10125 (§14.2 *Interface conformance*, v0.361): is this type
// argument a CONCRETE BUILT-IN GENERIC — a declaration-less Named ref the
// compiler knows INTRINSICALLY (`Array<int>`, `Dictionary<int, int>`) — as
// opposed to an OPEN type-parameter marker (`T`)?
//
// §14.2 *Interface conformance* enumerates the ways a type conforms to an
// interface: rules 1-4 and 7 read the CANDIDATE's own declaration's
// inheritance clause (its interface list, or its extension chain), rule 5
// reads a PRIMITIVE's standard-library declaration, and rule 6 reads a TYPE
// PARAMETER's own constraints. A built-in type has no user declaration at all
// — the compiler knows `Array<T>` intrinsically and resolves it to a
// declaration-less Named ref — so it lists no user interface in any
// inheritance clause, extends none, and is neither a primitive nor a type
// parameter: it conforms to no user interface and to no user class.
//
// A declaration-less Named ref is BOTH shapes at once — a built-in generic AND
// an open type-parameter marker — so the answer needs the resolver's own
// record of what the spelling bound to (`TypeRef::typeParam`, §27.8 v0.355):
// a spelling that bound to a TYPE PARAMETER of the scope it was resolved in is
// an open marker even when it spells a built-in's name (§27.8's `class
// Box<Guid>` case). Every other declaration-less Named ref is judged by the
// NAME test — a built-in type name is concrete, any other declaration-less
// name is a marker.
//
// The NAME fallback is what the naming site reads, so the two sites agree
// about a ref the resolver did not stamp.
bool isConcreteBuiltinGenericRef(const TypeRef* t);

// fix #10149 (§14.2 *Interface conformance*, v0.361): does this type argument
// conform to NO interface at this bound?
//
// §14.2 *Interface conformance* admits a candidate type to an interface
// exactly by rules 1-4 and 7 (the CANDIDATE's own declaration's inheritance
// clause, or its extension chain), rule 5 (a PRIMITIVE's standard-library
// declaration) or rule 6 (a TYPE PARAMETER's own constraints). A FUNCTION
// TYPE, an INLINE ARRAY and the UNIT type have NO user declaration at all —
// the compiler knows their shapes intrinsically (§27.1, §15.1, §4.7) — so
// they list no interface in any inheritance clause and extend none; none of
// them is a primitive (rule 5) nor a type parameter (rule 6). Each conforms
// to no interface at all, user-declared or built-in.
//
// The BOUND is the second half of the question. A bound naming a TYPE
// PARAMETER (`where T: U`) is decided by §14.2 *Type-parameter bounds* — by
// the SUBSTITUTION, not by conformance: a substitution IDENTICAL to U's own
// satisfies the bound, and any of these three shapes may be U's own
// substitution. Such a bound is a MARKER (a declaration-less name that is not
// a built-in type name) and this predicate answers false for it, leaving that
// question to the bound's own arm.
//
// Exposed as a free function so the type NAMING site
// (`Resolver::checkOneConstraint`, src/sema/TypeResolution_Checks.cpp — the
// #10104 / #10139 / #10140 arm) and the type-argument CALL site
// (`ExprTC::typeCall`'s method-generic constraint check,
// src/sema/ExprTypecheck_Calls.cpp — the #10149 arm) read the SAME answer and
// the two cannot drift.
bool typeArgConformsToNoInterface(const TypeRef* arg, const TypeRef* bound);

// fix #10156 (§14.2 *Interface conformance*, v0.361): does this type
// argument — a CONCRETE BUILT-IN GENERIC — conform to NO interface at a
// SYNTHESIZED BUILT-IN interface bound?
//
// §14.2 *Interface conformance* admits a candidate type to an interface
// exactly by rules 1-4 and 7 (the CANDIDATE's own declaration's inheritance
// clause, or its extension chain), rule 5 (a PRIMITIVE's standard-library
// declaration) or rule 6 (a TYPE PARAMETER's own constraints). A CONCRETE
// BUILT-IN GENERIC — `Array<int>`, `Dictionary<int, int>` — is a class the
// standard library DECLARES (stdlib §4.4: `public class Array<T>: IList<T>,
// ICollectionLiteralTarget<Array<T>, T>`), so rule 1 applies and the
// question is answered by that declaration's own interface list: the
// COLLECTION interfaces, and no others.
//
// The interfaces the compiler SYNTHESIZES are the comparison, equality,
// numeric and parsing family. The PRIMITIVES declare the comparison and
// equality pair (stdlib §9), the stdlib VALUE BUILTINS declare the same pair
// (stdlib §2.5/§2.6) and the numeric family is the stdlib's own static
// abstraction set (stdlib §2.19) — and NO built-in generic declares any of
// them: a built-in generic's own declaration lists the COLLECTION
// interfaces alone.
//
// The BOUND's half: a SYNTHESIZED BUILT-IN interface is one of the closed
// set `SemaContext::builtinInterfaceSym` mints a declaration for
// (`isSynthesizedBuiltinInterface`, Symbol.hpp). A USER-declared bound is
// answered by #10069's arm, and a DECLARATION-LESS bound (`IEnumerable<int>`)
// is DEFERRED by both sites.
//
// Exposed as a free function so the type NAMING site
// (`Resolver::checkOneConstraint`, src/sema/TypeResolution_Checks.cpp) and
// the type-argument CALL site (`ExprTC::checkMethodGenericConstraints`,
// src/sema/ExprTypecheck_Calls.cpp) read the SAME answer and the two cannot
// drift.
bool builtinGenericConformsToNoBuiltinIface(const TypeRef* arg,
                                            const TypeRef* bound);

// fix #8755 (§14.2 *Interface conformance*, v0.361): does this STDLIB VALUE
// BUILTIN type argument conform to this SYNTHESIZED BUILT-IN interface
// bound — judged by the STANDARD LIBRARY's own declaration?
//
// The verdict is three-valued, so a shape this predicate cannot decide is
// DEFERRED (the house rule: a refusal needs a decided answer, never a guess):
//
//   * `Conforms` — the standard library declares the conformance (stdlib §2.5
//     / §2.6: `public record TimeSpan: IComparable<TimeSpan>,
//     IEquatable<TimeSpan>`), so the argument satisfies the bound;
//   * `Rejects` — the standard library declares NO such conformance for this
//     type, so the argument does not satisfy the bound;
//   * `Defer` — the question is not this predicate's to answer (the argument
//     is not a stdlib value builtin, or the bound is not a synthesized
//     built-in interface), and the site's own arm decides it.
//
// THE STANDARD LIBRARY'S DECLARATIONS (docs/Bezel_Standard_Library.md, v0.361)
// — the table this predicate reads:
//
//   line 293  public record DateTime: IComparable<DateTime>, IEquatable<DateTime>
//   line 365  public record TimeSpan: IComparable<TimeSpan>, IEquatable<TimeSpan>
//   line 421  public record DateOnly: IComparable<DateOnly>, IEquatable<DateOnly>
//   line 436  public record TimeOnly: IComparable<TimeOnly>, IEquatable<TimeOnly>
//   line 482  public record Guid: IComparable<Guid>, IEquatable<Guid>
//
// §14.2 rule 2 admits a RECORD that lists the interface in its inheritance
// clause, and rule 5 reads the SAME standard-library declaration for a
// PRIMITIVE (stdlib §9 declares the primitives in record syntax, so `int`
// conforms to `IComparable<int>`). The stdlib value builtins are RECORDS in
// that same sense, so rule 2 is their conformance source — at their OWN type
// only (stdlib §2.8: "The stdlib's primitives and `string` conform to
// `IComparable<T>`/`IEquatable<T>` at their own type only ... both interfaces
// are invariant"; §2.9 for the equality pair).
//
// The OTHER stdlib value builtins the compiler knows declare NO interface at
// all — `CancellationToken` (stdlib §6.1), `Range<T>` (stdlib §9.8, which
// lists only `IEnumerable<T>`), `IntPtr` / `UIntPtr` (stdlib §10.0) and the
// span family (stdlib §4.14/§4.15/§3.3; §4.16: "They implement no common
// interface") — so each conforms to no synthesized built-in interface.
//
// WHY A NEW PREDICATE AND NOT ANOTHER ARM OF #10156's. #10156's predicate
// (`builtinGenericConformsToNoBuiltinIface`) answers "does this BUILT-IN
// GENERIC conform to NO synthesized built-in interface", and it carves the
// stdlib value builtins out wholesale ("it must keep its admission"). That
// carve-out is too broad: the stdlib value builtins keep their admission at
// the ONE interface their standard-library declaration names, and lose it
// everywhere else. This predicate answers that narrower question, and the
// #10156 arm keeps its own.
//
// Exposed as a free function so the type NAMING site
// (`Resolver::checkOneConstraint`, src/sema/TypeResolution_Checks.cpp) and
// the type-argument CALL site (`ExprTC::checkMethodGenericConstraints`,
// src/sema/ExprTypecheck_Calls.cpp) read the SAME answer and the two cannot
// drift.
enum class StdlibValueBuiltinIfaceConformance { Conforms, Rejects, Defer };

StdlibValueBuiltinIfaceConformance stdlibValueBuiltinConformsToBuiltinIface(
    const TypeRef* arg, const TypeRef* bound, SemaContext* ctx);

// fix #10467 / #10466 (spec §14.2 *Interface conformance* rules 1-4 and 7,
// spec §9.7 / §28.2, stdlib §2.18 / §9.8, v0.361): does this CANDIDATE type
// argument conform to this DECLARATION-LESS BUILT-IN interface bound?
//
// THE DECLARATION-LESS FAMILY. The built-in interfaces that carry NO
// synthesized declaration — `IEnumerable<T>`, `IFormattable`, `IDisposable`,
// `IList<T>`, `ISerializable`, … — are the reserved built-in interface heads
// (`common::isBuiltinInterfaceHead`, src/common/BuiltinRegistry.cpp). The
// compiler mints a `TypeSymbol` for only a CLOSED set of built-in interfaces
// (`SemaContext::isSynthesizedBuiltinInterfaceName`: `IComparable`,
// `IEquatable`, `IEqualityComparer`, `IReadOnlySpan`, `INumber`, `ISteppable`,
// `IParsable`, `IFailure`), so every head outside that set resolves to a
// Named ref with `declaration == nullptr`.
//
// THE DEFECT THIS ANSWERS. Both §14.2 sites DEFER a declaration-less bound
// ("Built-in bounds/args carry no base-type chain here; defer to avoid false
// positives" — the naming site's own words), and the deferral was written for
// the shapes the compiler's own tables decide (`Array<int>` conforms to
// `IEnumerable<int>` by its standard-library declaration). No table decided
// the question for a USER-declared RECORD, a USER-declared CLASS, or a STDLIB
// VALUE BUILTIN, so those candidates were admitted SILENTLY:
//
//   * a RECORD that lists no interface at all was admitted at
//     `where T: IEnumerable<int>` and at `where T: IFormattable`, while a
//     `string` at the same bound was REFUSED (#10467) — §14.2 rule 2 admits a
//     record only when it "lists I (or any interface extending I) in its
//     inheritance clause";
//   * a STDLIB VALUE BUILTIN (`TimeSpan`) was admitted at
//     `where T: IDisposable`, while a plain record at the same bound was
//     REFUSED (#10466) — §9.7: "Records cannot have destructors, `owned`
//     fields, or implement `IDisposable` — directly or through an interface
//     extending it", and the stdlib value builtins ARE records (stdlib
//     §2.5/§2.6/§6.1/§9.8/§10.0/§4.14/§4.15/§3.3).
//
// The verdict is three-valued, so a shape this predicate cannot decide is
// DEFERRED (the house rule: a refusal needs a decided answer, never a guess):
//
//   * `Conforms` — the candidate conforms, by §14.2's own rules;
//   * `Rejects` — the candidate does NOT conform, by §14.2's own rules;
//   * `Defer` — the question is not this predicate's to answer: the bound is
//     not a declaration-less built-in interface, the candidate is a PRIMITIVE
//     (§14.2 rule 5 — the primitives' own standard-library declarations,
//     #1867 / #8796 / #10486; the ROOT CLASS `Object` is the one primitive
//     this predicate DOES answer for — see the fix #10596 / #10595 note
//     below), a TYPE PARAMETER (rule 6), a FUNCTION TYPE /
//     INLINE ARRAY / UNIT type (#10104 / #10139), a NULLABLE argument (§14.2
//     admits no nullable argument at a type bound — #10500 — so a nullable
//     argument defers at every head BUT the two serialization heads, which
//     answer it: fix #10531, and the answer is a REFUSAL — fix #10615), a built-in
//     generic at a head its own declared hierarchy does NOT reach
//     (`Array<int>` — the compiler's own collection table; fix #10696
//     decides the heads it DOES reach), or — at
//     the SERIALIZATION heads (`ISerializable` / `IDeserializable`) — an
//     INTERFACE candidate, a STDLIB VALUE BUILTIN or a DECLARATION-LESS
//     candidate (fix #10531).
//
// A BUILT-IN GENERIC (fix #10696, spec §14.2 *Interface conformance* rule 1,
// §14.1 *Instantiation and its site*, stdlib §4.1 / §4.4 / §4.12, v0.361).
// `Array<string>` has NO user declaration, so rule 1 reads the STANDARD
// LIBRARY's declaration of it (stdlib §4.4: "public class Array<T>:
// IList<T>, ICollectionLiteralTarget<Array<T>, T>") — and §14.1 makes that
// reading EXACT: "An instantiation of a generic declaration is the
// constructed type ... obtained by SUBSTITUTING type arguments for its type
// parameters". So the interfaces the candidate reaches are the SUBSTITUTED
// ones — `IList<string>`, `IReadOnlyList<string>`, `ICollection<string>`,
// `IReadOnlyCollection<string>` and `IEnumerable<string>` (stdlib §4.1,
// §4.12) — and NOT the unsubstituted head names.
//
// THE DECIDED ANSWER IS THE USER PATH'S OWN. The candidate's declared
// hierarchy is read from the compiler's own model of the standard library's
// collection-to-interface relation (`builtinInterfaceAncestorsOf`,
// sema/BuiltinInterfaceAncestors.hpp — the stdlib §4.1 / §4.12 chain at the
// candidate's OWN instantiation) and compared with the bound by the SAME
// function the user-declared candidate's arm reads (`builtinIfaceArgsMatch` —
// the #10532 comparison), so the two paths cannot drift and this is not a
// second conformance engine.
//
// ONLY THE HEADS THE CANDIDATE'S OWN HIERARCHY REACHES ARE DECIDED. A head
// OUTSIDE it — the disposal family (`IDisposable`, §28.2), `IFormattable`
// (stdlib §2.18), the serialization vocabulary (stdlib §2.14 / §2.15) — asks
// a DIFFERENT question (does the candidate conform AT ALL there?), and the
// base's answer for it is unchanged. A candidate the compiler's own table
// does not model (the arity-2 `Dictionary<K,V>`) has no hierarchy to read and
// defers as before.
//
// THE SERIALIZATION VOCABULARY (fix #10531, stdlib §2.14 / §2.15, §9.8,
// v0.361). `ISerializable` and `IDeserializable` are DECIDED here, by
// §14.2's rules 1, 2, 4 and 7 — the candidate's OWN declaration's
// inheritance clause: a DECLARED candidate conforms exactly when it LISTS
// that head (in its own inheritance clause or through a user base), and a
// candidate that lists neither does NOT conform. The two §14.2 sites
// therefore agree: the type NAMING site refuses `Repo<PlainRec>` at
// `where T: ISerializable` exactly as the type-argument CALL site refuses
// `Helper.Make<PlainRec>()` at the same bound, which §14.1 (*Instantiation
// and its site*) requires. Before this, the CALL site asked the question in
// an arm of its own and the NAMING site had no answer for it at all, so the
// same candidate got opposite verdicts at the two sites.
//
// §14.2 rule 3 — an INTERFACE candidate conforms when the bound's head is in
// the candidate's own extension chain — is DECIDED at the two serialization
// heads (fix #10590, v0.363): an interface candidate is admitted exactly when
// it LISTS the head (or extends an interface that does), the same answer
// every other declaration-less built-in head gives it. The base DEFERRED the
// question there, so an interface that extended NOTHING was admitted at
// `where T: ISerializable` while the SAME candidate was refused at every
// other head.
//
// A STDLIB VALUE BUILTIN is DECIDED at the two serialization heads too (fix
// #10590, v0.363): §14.2 rule 2, read at the standard library's own
// declaration — the stdlib value builtins are RECORDS (§9.7) and none of them
// lists a serialization head (stdlib §2.5 / §2.6 / §6.1 / §9.8 / §10.0), so
// none of them conforms. The base deferred the question there, so a stdlib
// value builtin was admitted at the two heads while the SAME candidate was
// refused at every other head.
//
// A NULLABLE BOUND (`where T: ISerializable?`) is a §14.2 DECLARATION error
// this compiler does not enforce, and the conformance question does not
// depend on the bound's nullability — so the two serialization heads are
// answered even at such a bound, which is what keeps the CALL site's verdicts
// unchanged by the routing (fix #10531).
//
// A NULLABLE ARGUMENT at one of the two serialization heads is ANSWERED too,
// for the same reason (§14.2 *Type bounds*: "a class or interface bound
// admits only non-nullable substitutions"): the deferral for a nullable
// argument sat BEFORE the serialization arm, so the CALL site — which asks
// this shared predicate — fell through to ADMISSION, and `Helper.Make<PlainRec?>()`
// at `where T: ISerializable` compiled where the base REFUSED it.
//
// fix #10615 (spec §14.2 *Type bounds*, §14.1 *Instantiation and its site*,
// v0.362): the answer is a REFUSAL — a nullable type argument satisfies NO
// type bound, so the two serialization heads refuse EVERY nullable argument,
// the one whose declaration lists the head included, and WHATEVER ITS KIND —
// a record, a class, an enum, a choice, an interface, a primitive, a built-in
// generic, a stdlib value builtin. The NAMING site
// (`Resolver::checkOneConstraint`) already refused every nullable argument at
// every type bound (fix #10107), so this answer — the ONE predicate both
// sites read — is now the naming site's answer, and §14.1's "it fires at
// every such site" holds at the two serialization heads. The answer is read
// BEFORE the shapes the arm defers (a PRIMITIVE, a declaration-less
// candidate), because the rule is decided on the argument ALONE; their
// NON-NULLABLE verdicts are unchanged (#1867's primitive table).
//
// fix #10590 (spec §14.2 *Interface conformance* rules 2 and 3, stdlib
// §2.5 / §2.6 / §6.1 / §9.8 / §10.0, v0.363): the two gaps the arm carried
// are closed — an INTERFACE candidate and a STDLIB VALUE BUILTIN are now
// DECIDED at the two heads, the way every other declaration-less built-in
// head decides them (an interface candidate by §14.2 rule 3, a stdlib value
// builtin by §14.2 rule 2 read at the standard library's own declaration).
// Their NULLABLE verdicts are unchanged (fix #10615 refuses every nullable
// argument at the two heads, whatever its kind).
//
// Every OTHER head keeps its deferral for a nullable argument — that head's
// own nullable question is a separate defect (#10500), and a refusal needs a
// DECIDED answer, never a guess.
//
// fix #10596 (spec §14.2 *Interface conformance* rule 1, §8.1, §28.2, stdlib
// §2.10, v0.361): the ROOT CLASS `Object` is a candidate this predicate
// ANSWERS for, though the compiler models it as a PRIMITIVE lookup key
// (`PrimitiveType::Object`, TypeRef.hpp) — the spec declares it a CLASS
// (§8.1: `public class Object`), so rule 1 decides it, not rule 5:
//
//   * `Conforms` — the bound names `IDisposable` ALONE (narrow #10596: the
//     implicit clause names that head only, not the rest of the disposal
//     family, which `Object` does not list): "T is a class
//     that … conforms implicitly — every class conforms to `IDisposable`
//     without listing it" (§28.2), and stdlib §2.10 states the bound as one:
//     "The constraint `where T: IDisposable` admits every class …". `Object`
//     is a class, so it conforms — exactly as a user-declared class does;
//   * `Rejects` — every OTHER head. `Object` lists NO interface in its
//     inheritance clause (§8.1) and stdlib §9 declares NO `Object` record, so
//     its standard-library declaration lists NO interface: it conforms to
//     nothing else.
//
// fix #10595 (spec §14.2 *Interface conformance* rules 1 and 5, §8.1, stdlib
// §9, v0.361): that second bullet is now REJECTS, not DEFER — the question is
// DECIDED (rule 1 reads the inheritance clause, rule 5 reads the
// standard-library declaration, and both read NOTHING for `Object`), so the
// refusal needs no guess. The verdict does not depend on WHICH head the bound
// names: §14.2's rule asks the CANDIDATE, and `Object` is a candidate that
// conforms to nothing.
//
// fix-forward of #10595 (spec §14.2 *Interface conformance* rules 1 and 5,
// §8.1, stdlib §2.14 / §9, v0.361): the "every OTHER head" bullet covers the
// SERIALIZATION vocabulary too — `ISerializable` / `IDeserializable` are NOT
// an exception for `Object`. Rule 1 reads `Object`'s inheritance clause
// (§8.1 lists no interface, and the only implicit conformance rule 1 grants
// is the `IDisposable` one, §28.2), rule 5 reads the standard-library
// declaration (stdlib §9 declares no `Object` record), and stdlib §2.14 says
// the same from the other side — `ISerializable` / `IDeserializable` are "the
// capability interfaces a serializable type DECLARES", so a type opts in by
// listing them (§9.8). `Object` lists neither, so it conforms to neither.
//
// The two §14.2 sites read the same answer for `Object`.
//
// THE BUILT-IN INTERFACE HIERARCHY. §14.2 rule 1 admits a class that "lists I
// (or any interface extending I) in its inheritance clause" — and the
// standard library's built-in interfaces EXTEND one another (stdlib §4.1:
// `IList<T>` extends `IReadOnlyList<T>` and `ICollection<T>`, which extend
// `IReadOnlyCollection<T>`, which extends `IEnumerable<T>`; stdlib §4.2:
// `IOwningList<T>` extends `IReadOnlyList<T>` and `IOwningCollection<T>`;
// stdlib §5: `IGrouping<TKey, T>` and `IOrderedEnumerable<T>` extend
// `IEnumerable<T>`; stdlib §2.10 / §4.12: `IAsyncDisposable` and
// `IEnumerator<T>` extend `IDisposable`). So the candidate's listed built-in
// heads are closed over those edges before they are compared with the bound's
// head — the `IDisposable` half of that closure is the standard library's own
// disposal-family table (`common::kBuiltinDisposalFamilyHeads`,
// src/common/BuiltinRegistry.cpp), read rather than copied.
//
// THE STANDARD LIBRARY'S DECLARATIONS (docs/Bezel_Standard_Library.md,
// v0.361) — the table the stdlib-value-builtin arm reads. Each stdlib value
// builtin is a `public record`, and each lists the interfaces below and NO
// other built-in interface:
//
//   line 5579  public record Range<T>: IEnumerable<T>          (§9.8)
//   line 293   public record DateTime: IComparable<DateTime>, IEquatable<DateTime>
//   line 365   public record TimeSpan: IComparable<TimeSpan>, IEquatable<TimeSpan>
//   line 421   public record DateOnly: IComparable<DateOnly>, IEquatable<DateOnly>
//   line 436   public record TimeOnly: IComparable<TimeOnly>, IEquatable<TimeOnly>
//   line 482   public record Guid: IComparable<Guid>, IEquatable<Guid>
//   line 3878  public record CancellationToken                   (§6.1)
//   line 5633  public record IntPtr                              (§10.0)
//   line 5654  public record UIntPtr                             (§10.0)
//   line 2724  public record Span<T>(...)                        (§4.14)
//   line 2892  public record ReadOnlySpan<T>(...)                (§4.14)
//   line 1515  public record ReadOnlyStringSpan(...)             (§3.3)
//   line 3244  public record ArraySpan<T>(...)                   (§4.15)
//   line 3320  public record ReadOnlyArraySpan<T>(...)           (§4.15)
//
// (the comparison pair is the SYNTHESIZED family, answered by #8755's
// `stdlibValueBuiltinConformsToBuiltinIface`, not here), plus §2.18's
// compiler-provided formattability: "The primitive and temporal types are
// intrinsically formattable (they behave as conforming implementations
// without declaring the interface)" — so `DateTime`, `DateOnly`, `TimeOnly`,
// `TimeSpan` and `Guid` conform to `IFormattable` without declaring it.
//
// Exposed as a free function so the type NAMING site
// (`Resolver::checkOneConstraint`, src/sema/TypeResolution_Checks.cpp) and
// the type-argument CALL site (`ExprTC::checkMethodGenericConstraints`,
// src/sema/ExprTypecheck_Calls.cpp) read the SAME answer and the two cannot
// drift.
enum class DeclLessBuiltinIfaceConformance { Conforms, Rejects, Defer };

DeclLessBuiltinIfaceConformance candidateConformsToDeclLessBuiltinIface(
    SemaContext& ctx, const TypeRef* arg, const TypeRef* bound);

// fix #10847 (§11.2, §14.2, v0.368): the method of the user type `decl` that
// implements the method `member`, of `arity` parameters, of a built-in
// interface the type lists. It is the member that MATCHES the interface's
// declaration by §11.2, judged at the declaration of the type, so an overload
// of the same name never stands in for it, whatever the declaration order. It
// may be abstract: a call dispatches through it. Null when none matches.
MethodSymbol* builtinIfaceMethodWitness(SemaContext& ctx,
                                        const TypeSymbol* decl,
                                        std::string_view member,
                                        std::size_t arity);

// fix #10938 (§11.1, §11.2, v0.368): one instantiation of a built-in interface
// that a type lists, and the method of the type that implements the member
// there.
struct BuiltinIfaceWitness {
    const TypeRef* listed;
    MethodSymbol* method;
};

// The witnesses of `iface`'s method `member` for the user type `decl` at
// `args`, one for each instantiation of `iface` that the type or a base of it
// lists, the type's own first. A type may list an interface at several
// instantiations (§11.1), and §11.2 matches each on its own. A witness may be
// abstract.
std::vector<BuiltinIfaceWitness> builtinIfaceMethodWitnesses(
    SemaContext& ctx, const TypeSymbol* decl, const std::vector<TypeRef*>& args,
    std::string_view iface, std::string_view member, std::size_t arity);

// fix #10486 / #10564 (spec §14.2 *Interface conformance* rule 5, stdlib §2.8
// / §2.9 / §2.19 / §9, v0.361): does this PRIMITIVE type argument conform to
// this STDLIB-PROVIDED interface bound — `IComparable<Q>` / `IEquatable<Q>`
// (the COMPARISON family) or `INumber<Q>` / `ISteppable<Q>` / `IParsable<Q>`
// (the STATIC ABSTRACTIONS) — judged by the STANDARD LIBRARY's own
// declarations?
//
// The verdict is three-valued, so a shape this predicate cannot decide is
// DEFERRED (the house rule: a refusal needs a decided answer, never a guess):
//
//   * `Conforms` — the standard library declares this primitive at this
//     instantiation (stdlib §2.8: "The stdlib's primitives and `string`
//     conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//     (`Int32: IComparable<int>`, …); both interfaces are invariant"; stdlib
//     §2.19: the numeric tower conforms to `INumber<T>`/`ISteppable<T>`/
//     `IParsable<T>`, and `char` to `ISteppable<char>`/`IParsable<char>`), so
//     the argument satisfies the bound — `int` at `IComparable<int>`, `string`
//     at `IEquatable<string>`, `int` at `INumber<int>`, `char` at
//     `ISteppable<char>`;
//   * `Rejects` — the bound names an instantiation at which this primitive
//     does NOT conform: another primitive (`int` at `IComparable<long>`), a
//     stdlib value builtin (`int` at `IComparable<TimeSpan>`), or any other
//     concrete named type — the interfaces are INVARIANT, so `int` is not an
//     `IComparable<TimeSpan>`; and the ROOT CLASS `Object` at ANY
//     instantiation of the comparison family — it conforms to NOTHING (§8.1:
//     it lists no interface in its inheritance clause; stdlib §9 declares no
//     `Object` record, so its standard-library declaration lists no interface;
//     stdlib §2.8: "no `IComparable<Object>`/`IEquatable<Object>` view of
//     them exists"), so the answer does not depend on the instantiation
//     (fix #10472);
//   * `Defer` — the question is not this predicate's to answer: the bound's
//     argument is an OPEN type-parameter marker (`where S: IComparable<T>`),
//     whose substitution may be this primitive, or the bound's head is not one
//     of the five interfaces above (the other synthesized built-in
//     interfaces keep their own verdicts).
//
// THE STANDARD LIBRARY'S DECLARATIONS (docs/Bezel_Standard_Library.md, v0.361)
// — the table this predicate reads. stdlib §9 declares each primitive in
// record syntax, so §14.2 rule 5 reads it as the primitive's conformance
// source, and each declares the comparison pair AT ITS OWN TYPE:
//
//   line 5230  public record Int32: IComparable<int>, IEquatable<int>
//   line 5276  public record Double: IComparable<double>, IEquatable<double>
//   line 5315  public record Float: IComparable<float>, IEquatable<float>
//   line 5357  public record Decimal: IComparable<decimal>, IEquatable<decimal>
//   line 5388  public record Boolean: IEquatable<bool>
//   line 5404  public record Char: IComparable<char>, IEquatable<char>
//   line 5442  public class String: IEnumerable<char>, IComparable<string>, IEquatable<string>
//
// (`Boolean` declares no `IComparable` conformance at all — stdlib §9.4 —
// so `bool` is refused at the comparison interface, `IComparable<bool>`.)
//
// THE STATIC ABSTRACTIONS (stdlib §2.19, v0.361) — the second family, with
// its OWN authority and its OWN own-type rule:
//
//   line 1232  public interface INumber<T> where T: INumber<T>
//   line 1242  public interface ISteppable<T> where T: ISteppable<T>
//   line 1248  public interface IParsable<T> where T: IParsable<T>
//
//   Conformances (stdlib §2.19): "`byte`, `sbyte`, `short`, `ushort`, `int`,
//   `uint`, `long`, `ulong`, `float`, `double`, `decimal` conform to all
//   three; `char` to `ISteppable<char>` and `IParsable<char>`" — and each
//   interface's OWN declaration is self-referential (`where T: INumber<T>`),
//   so a CONFORMER IS THE TYPE ARGUMENT ITSELF: `int` conforms to
//   `INumber<int>` and to no other instantiation.
//
// WHY A NEW PREDICATE AND NOT A CHANGE TO #1867's TABLE. The historical table
// (`TypeRef::primitiveConformsToBuiltinInstanceIface`, TypeRef.hpp) answers
// the COMPARISON family's question for the case where the bound's argument is
// itself a PRIMITIVE, and DEFERS when the argument is anything else — a named
// type, a type parameter. That deferral is the DEFECT #10486 reports: a bound
// spelled with another stdlib type (`IComparable<TimeSpan>`) left the question
// undecided, so the primitive was admitted. This predicate keeps the
// historical table for the primitive-argument case and decides the NAMED
// argument case beside it, so the two cannot drift apart.
//
// fix #10564 (stdlib §2.19, v0.361): the STATIC ABSTRACTIONS joined this
// predicate. Their table (`TypeRef::primitiveConformsToStaticIface`,
// TypeRef.hpp) is TWO-VALUED — it answers only "does this primitive conform
// to this static abstraction AT ALL" — and it has no named-argument case, so
// a bound spelled with another type (`INumber<TimeSpan>`) left the question
// undecided and the primitive was ADMITTED. The static family reads its own
// authority (stdlib §2.19) here, beside the comparison family's (stdlib §2.8
// / §2.9), so that the four §14.2 / §26.5.1 sites read ONE answer for BOTH
// families.
//
// Exposed as a free function so the type NAMING site
// (`Resolver::checkOneConstraint`, src/sema/TypeResolution_Checks.cpp), the
// type-argument CALL site (`ExprTC::checkMethodGenericConstraints`,
// src/sema/ExprTypecheck_Calls.cpp), the §14.2 *type-parameter bounds*
// reader (`primitiveRejectedByBuiltinInterfaceSubstitution`,
// src/sema/ExprTypecheck_Calls.cpp) and the §26.5.1 applicability filter
// (`extPrimitiveBuiltinBoundViolated`, src/sema/ExprTypecheck.cpp) read the
// SAME answer and cannot drift.
enum class PrimStdlibIfaceConformance { Conforms, Rejects, Defer };

PrimStdlibIfaceConformance primitiveConformsToStdlibIface(
    PrimitiveType p, std::string_view ifaceHead,
    const std::vector<TypeRef*>& boundArgs);

// fix #9382 (§14.2 *Interface conformance* rule 1, stdlib §1 / §2.17,
// v0.377): does this BUILT-IN CLASS — a compiler-known class with no user
// declaration (`FormatException`, `StringBuilder`, `Random`,
// `CancellationTokenSource`, …) — conform to this SYNTHESIZED BUILT-IN
// interface bound (`IFailure`, `IComparable<T>`, …)?
//
// THE GAP THIS ANSWERS. §14.2 rule 1 reads the CANDIDATE's own
// declaration's inheritance clause, and the standard library declares the
// built-in classes it declares (stdlib §4.4 `Array<T>`,
// stdlib §6.5 `EventSource<T>`, stdlib §2.17 the marked exception
// classes, …). The
// compiler's own tables already answer the question for the FAMILIES it
// models — a built-in GENERIC (`Array<int>`) at a synthesized bound
// (#10156's `builtinGenericConformsToNoBuiltinIface`), a STDLIB VALUE
// BUILTIN (`DateTime`) at one (#8755's
// `stdlibValueBuiltinConformsToBuiltinIface`), a PRIMITIVE (`int`) at one
// (#10486's `primitiveConformsToStdlibIface`) — but NOT for a built-in
// CLASS. So a built-in class reached a synthesized bound and was ADMITTED
// silently: `Check.Fails<FormatException>(…)` at `where TEx: Exception,
// IFailure` compiled, and the issue's own text names the shape —
// "`FormatException` does not implement `IRetry`, so the call is a compile
// error".
//
// THE ANSWER IS THE STANDARD LIBRARY'S OWN DECLARATIONS, read through the
// house's ONE authority for the failure marker
// (`common::isBuiltinFailureMarkedException`, src/common/BuiltinRegistry.cpp
// — the predicate codegen reads to put `btd$IFailure` in each marked class's
// runtime descriptor, and the one the unreachable-arm analysis reads). The
// stdlib's marked classes are `IOException` and the classes deriving from it
// (stdlib §7.5), `TimeoutException` (stdlib §6.1), `ChannelClosedException`
// and `ChannelFullException` (stdlib §6.9) — and NOTHING else (stdlib §1 /
// §2.17: "`FormatException`, `SerializationException`" and the other
// program-caused classes "make no statement").
//
// The verdict is three-valued, so a shape this predicate cannot decide is
// DEFERRED (the house rule: a refusal needs a DECIDED answer, never a
// guess):
//
//   * `Conforms` — the standard library declares the conformance: the
//     `IFailure`-marked classes, at the `IFailure` head;
//   * `Rejects` — the standard library declares NO such conformance: every
//     other built-in class at `IFailure`, and EVERY built-in class at every
//     OTHER synthesized head (`IComparable`, `IEquatable`,
//     `IEqualityComparer`, `IReadOnlySpan`, `INumber`, `ISteppable`,
//     `IParsable` — the standard library declares those for the PRIMITIVES
//     (stdlib §9) and the stdlib value builtins (stdlib §2.5 / §2.6 /
//     §2.19) alone, and for no built-in class);
//   * `Defer` — the question is not this predicate's to answer: the bound
//     is not a synthesized built-in interface, the candidate is not a
//     built-in CLASS (a built-in GENERIC, a STDLIB VALUE BUILTIN, a
//     PRIMITIVE, a built-in INTERFACE — each has its own predicate or its
//     own §14.2 rule), or the candidate's name is not a compiler-known
//     built-in class at all.
//
// Exposed as a free function so the type NAMING site
// (`Resolver::checkOneConstraint`, src/sema/TypeResolution_Checks.cpp) and
// the type-argument CALL site (`ExprTC::checkMethodGenericConstraints`,
// src/sema/ExprTypecheck_Calls.cpp) read the SAME answer and the two cannot
// drift.
enum class BuiltinClassSynthIfaceConformance { Conforms, Rejects, Defer };

BuiltinClassSynthIfaceConformance builtinClassConformsToSynthBuiltinIface(
    const TypeRef* arg, const TypeRef* bound);

// Is `m` declared `public`, as a member must be to match an interface member
// (§11.2)? A member that writes no visibility counts as public.
bool memberIsPublic(const Symbol* m);

}  // namespace bezel::sema
