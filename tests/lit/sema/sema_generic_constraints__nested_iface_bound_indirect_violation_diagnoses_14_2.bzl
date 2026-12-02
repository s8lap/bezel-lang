// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// Ported from tests/sema/generic_constraints_test.cpp
//   (BEZEL_TEST sema_generic_constraints, nested_iface_bound_indirect_violation_diagnoses_14_2).
//
// fix #10046 (spec §14.2 *A type parameter as the type argument* case 1,
// v0.361): the diagnostic MOVES from the instantiation `Box<Plain>` to the
// NAMING `C<W>` — the naming is where the constraint is stated, and
// `Box`'s parameter `W` declares no constraints, so it is not satisfied
// there. Before the fix the plain interface bound was deferred to `Box`'s
// instantiation sites, so the diagnostic named the argument `Plain` at
// `Box<Plain>` and the naming itself was never examined.
module M;
interface IFoo method F(); end IFoo;
class Plain end Plain;
class C<T> where T: IFoo private _x: T?; end C;
class Box<W>
  private _b: C<W>?;
  // CHECK: :[[@LINE-1]]:{{[0-9]+}}: type argument `W` does not satisfy the constraint `where T: IFoo`
  // CHECK-SAME: (§14.2)
end Box;
class App private _u: Box<Plain>?; end App;
