// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s
//
// The ACCEPTING TWIN of
// `sema_generic_constraints__nested_iface_bound_indirect_satisfied_ok_14_2.bzl`
// (fix #10046, spec §14.2 *A type parameter as the type argument* case 1 and
// *Interface conformance* rule 6, v0.361).
//
// The naming `C<W>` inside `class Box<W>` STATES the bound `W: IFoo`. Here
// `Box`'s parameter `W` DOES declare it (`where W: IFoo`), so the constraint
// is satisfied at the naming — "`P` satisfies the constraint exactly when its
// constraints guarantee it at every substitution they admit" — and the program
// compiles. The two files differ by exactly that one `where` clause.
//
// Clean-compile ACCEPT control: bezelc -c must exit zero and emit no diagnostics.
module M;
interface IFoo method F(); end IFoo;
class Impl : IFoo public method F() end F; end Impl;
class C<T> where T: IFoo private _x: T?; end C;
class Box<W> where W: IFoo private _b: C<W>?; end Box;
class App private _u: Box<Impl>?; end App;

// NODIAG-NOT: error
// NODIAG-NOT: §
