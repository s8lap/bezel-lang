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

}  // namespace bezel::sema
