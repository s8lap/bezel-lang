// Ported from tests/sema/property_override_signature_1614_test.cpp
//   (BEZEL_TEST sema_prop_override_1614, abstract_shorthand_override_ok).
//
// §12.5 / #1614: overriding an abstract property with an expression-bodied
// get-only property is the canonical idiom and must compile.
//
// fix #11266 (§12.5, v0.376): the abstract shorthand declares its accessors
// as an auto-property does — `public abstract property Name: string;` has a
// `get` AND a `set` — so the base here spells the READ-ONLY form
// (`abstract readonly property`), the only form a get-only override may
// override (§12.1: an override declares the accessors of the overridden
// member, and no others).
//
// Clean-compile ACCEPT control: bezelc -c must exit zero and emit no diagnostics.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module M; abstract class Base public abstract readonly property Name: string; end Base; class D : Base public override property Name: string => "d"; end D;

// NODIAG-NOT: error
// NODIAG-NOT: §
