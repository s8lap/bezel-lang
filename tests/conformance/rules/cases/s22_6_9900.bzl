//! case: s22_6_9900
//! doc: spec
//! section: 22.6
//! title: a narrowed nullable argument binds a bare type parameter to the non-nullable type
//! rule: **The argument's static type** is its type at the call: a read of a binding
//!   [§7.4](#sec-member-access-on-nullable-values) has narrowed non-null is of its non-nullable type
//! cites: 22.6, 14.5, 7.4
//! expect: run
//! stdout: 3
//! notes: Harvested from the #10476 review's harvest list (r46-rev-10476-ff, §9, item F-4 — the
//!   issue's headline repro, probe_row2.bzl). THE SPEC'S VERDICT: the program compiles, runs and
//!   prints `3`. The deciding sentences are three: §22.6 (spec line 4901) "**The argument's static
//!   type** is its type at the call: a read of a binding §7.4 has narrowed non-null is of its
//!   non-nullable type"; §14.5 phase 1 (spec lines 2761-2762) "a parameter type that is a bare type
//!   parameter `X` binds `X` to the argument's static type"; and §7.4's narrowing, which is what
//!   makes the read of `n` a read of an `int`.
//!   THE TRACE: inside `if n <> null then` the read of `n` is narrowed non-null (§7.4), so at the
//!   call `S.Same(n)` the argument's static type is `int` (§22.6). The parameter of `Same` is a
//!   BARE type parameter, so phase 1 binds `T` to the argument's static type, `int` (§14.5). The
//!   declared result type `T` is therefore `int`, and `var s: int := S.Same(n)` is exact. The
//!   program prints 3.
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): compiles, rc=0,
//!   prints `3`.
//!   THE DELETION TEST: the same program with the narrowing removed — `var s: int := S.Same(n);`
//!   outside the `if n <> null` guard — is REFUSED, rc=1, with the diagnostic "the initializer for
//!   `s` is nullable but the target type is non-nullable (§7)". So the narrowing is load-bearing and
//!   the row does not rest on a spelling the compiler happens to accept.
//!   The un-narrowed twin, where the argument's static type is the NULLABLE declared type and the
//!   target is nullable too, is s22_6_9901.
module Conf;
// trace: §22.6 (spec line 4901): "The argument's static type is its type at the call: a read of a
// binding §7.4 has narrowed non-null is of its non-nullable type". Inside `if n <> null then` the
// read of n is narrowed non-null, so its static type at the call is `int`. §14.5 phase 1 (spec
// lines 2761-2762): "a parameter type that is a bare type parameter `X` binds `X` to the argument's
// static type" — the parameter of Same is a bare `T`, so `T` is `int`, and the declared result type
// `T` is `int`. The target `var s: int` is exact. The program prints 3.
public class S
  public static method Same<T>(x: T): T return x; end Same;
end S;
public class Program
  public static method Run(n: int?)
    if n <> null then
      var s: int := S.Same(n);
      Console.WriteLine(s);
    end if;
  end Run;
  public static method Main(): int
    Run(3);
    return 0;
  end Main;
end Program;
