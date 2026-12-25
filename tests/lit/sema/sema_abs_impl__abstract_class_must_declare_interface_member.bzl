// Ported from tests/sema/abstract_impl_test.cpp
//   (BEZEL_TEST sema_abs_impl, abstract_class_neednt_implement).
//
// The OLD reading of this row — "an abstract class need not implement the
// members of the interface it lists" — is GONE (spec §11.2 / §12.5, v0.377,
// #11330):
//
//   §11.2 (v0.377): "**An abstract class has every member of the interfaces it
//   lists.** An `abstract` or `closed` class that lists an interface has every
//   member that the interface declares or inherits from an interface it
//   extends, as any other class does. A member that the class neither
//   implements nor inherits in a matching form is declared `public abstract`
//   (§12.5), and leaving it out is a compile error at the class"
//
// So the class that lists the head and leaves the member out is REFUSED at its
// declaration. The §12.5 excuse still stands for a member the class INHERITS
// from its base ("An abstract class need not override every abstract member of
// its base") — the corpus case `s12_5_8901` pins that shape.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module M; interface IDoer method Do(); end IDoer; abstract class Partial : IDoer end Partial;

// CHECK: :{{[0-9]+}}:{{[0-9]+}}: abstract class `Partial` does not implement interface member `Do` of `IDoer`
// CHECK-SAME: (§11.2 / §12.5)
