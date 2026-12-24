// Ported from tests/sema/property_override_signature_1614_test.cpp
//   (BEZEL_TEST sema_prop_override_1614, abstract_indexer_override_ok).
//
// §23 / §12.5 / #1614: an abstract indexer overridden by a matching indexer
// compiles.
//
// fix #11266 (§12.5, v0.376): the abstract shorthand declares its accessors
// as an auto-property does — a `get` AND a `set` — so the base here spells
// the READ-ONLY form, the only form a get-only override may override
// (§12.1).
//
// Clean-compile ACCEPT control: bezelc -c must exit zero and emit no diagnostics.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module M; abstract class Base public abstract readonly property [i: int]: int; end Base; class D : Base public override property [i: int]: int => i; end D;

// NODIAG-NOT: error
// NODIAG-NOT: §
