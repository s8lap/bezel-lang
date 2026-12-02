// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s
//
// The ACCEPTING TWIN of the self bound (fix #10046, spec §14.2 *A type
// parameter as the type argument* case 1, v0.361).
//
// `Sorter<T> where T: IComparable<T>` declares a SELF bound — the constraint's
// own parameter appears as the bound's type ARGUMENT. Named `Sorter<A>` inside
// `class Wrap<A>`, the naming states `A: IComparable<A>` (the argument
// substituted for the self reference), and `Wrap`'s parameter `A` DECLARES
// that very bound (`where A: IComparable<A>`) — so `A`'s own constraints
// guarantee it, and the naming is ADMITTED.
//
// This is the accept side of the second half of #10046: the self bound is
// decided AT THE NAMING SITE (by the argument parameter's own constraints),
// and a parameter that declares the bound is satisfied there. The rejecting
// twin — the same naming over an UNCONSTRAINED parameter — is the second row
// of `tests/sema/constraint_open_param_plain_bound_10046_test.cpp`.
//
// The plain interface bound's accept twin is
// `sema_generic_constraints__nested_iface_bound_indirect_satisfied_ok_14_2_constrained.bzl`.
//
// Clean-compile ACCEPT control: bezelc -c must exit zero and emit no diagnostics.
module M;
public class Sorter<T> where T: IComparable<T>
end Sorter;
public class Wrap<A> where A: IComparable<A>
  private _s: Sorter<A>?;
end Wrap;
public class Program public static method Main() Console.WriteLine("ok"); end Main; end Program;

// NODIAG-NOT: error
// NODIAG-NOT: §
