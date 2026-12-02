// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// Ported from tests/sema/generic_constraints_test.cpp
//   (BEZEL_TEST sema_generic_constraints, nested_iface_bound_indirect_satisfied_ok_14_2).
//
// fix #10046 (spec §14.2 *A type parameter as the type argument* case 1,
// v0.361): the naming `C<W>` inside `class Box<W>` STATES the bound `W: IFoo`,
// and `Box`'s parameter `W` declares NO constraints — so the constraint is not
// satisfied at the naming, and the naming is REFUSED there, whether or not
// `Box` is ever instantiated.
//
// This file was a clean-compile ACCEPT control before #10046: the plain
// interface bound was DEFERRED to `Box`'s instantiation sites, and `Box` has
// none, so the naming was never examined at all. The accepting twin of this
// shape — `class Box<W> where W: IFoo`, where the parameter DOES declare the
// bound — is
// `sema_generic_constraints__nested_iface_bound_indirect_satisfied_ok_14_2_constrained.bzl`.
module M;
interface IFoo method F(); end IFoo;
class Impl : IFoo public method F() end F; end Impl;
class C<T> where T: IFoo private _x: T?; end C;
class Box<W>
  private _b: C<W>?;
  // CHECK: :[[@LINE-1]]:{{[0-9]+}}: type argument `W` does not satisfy the constraint `where T: IFoo`
  // CHECK-SAME: (§14.2)
end Box;
class App private _u: Box<Impl>?; end App;
