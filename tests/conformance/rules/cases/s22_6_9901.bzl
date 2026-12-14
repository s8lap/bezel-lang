//! case: s22_6_9901
//! doc: spec
//! section: 22.6
//! title: an un-narrowed nullable argument binds a bare type parameter to the nullable type
//! rule: **The argument's static type** is its type at the call
//! cites: 22.6, 14.5, 7.4
//! expect: run
//! stdout: null
//! notes: Harvested from the #10476 review's harvest list (r46-rev-10476-ff, §9, item F-3 — the
//!   removed row's admitting twin, probe_c5.bzl, "now unpinned ANYWHERE"). THE SPEC'S VERDICT: the
//!   program compiles, runs and prints `null`. The deciding sentences are three: §22.6 (spec line
//!   4901) "**The argument's static type** is its type at the call" — the read of `n` here is NOT a
//!   narrowed read, so the type at the call is the declared `int?`; §14.5 phase 1 (spec lines
//!   2761-2762) "a parameter type that is a bare type parameter `X` binds `X` to the argument's
//!   static type"; and §7.4, which does not narrow `n` here.
//!   THE TRACE: `n` is declared `int?` and is not narrowed at the call, so the argument's static
//!   type is `int?` (§22.6). The parameter of `Same` is a BARE type parameter — the parameter
//!   position's own `?` is absent — so phase 1's first bullet binds `T` to the argument's static
//!   type, `int?`, and NOT to `int`: phase 1's second bullet, "`X?` binds through the nullable
//!   wrapping", is about the PARAMETER position's own `?` and does not apply here (§14.5). The
//!   declared result type `T` is therefore `int?`, `var s: int? := S.Same(n)` is exact, and `s`
//!   holds the `null` the argument carried. The program prints `null`.
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): compiles, rc=0,
//!   prints `null`.
//!   THE TWO MUTANTS: with the TARGET made non-nullable (`var s: int := S.Same(n);`) the program is
//!   REFUSED, rc=1, with the diagnostic "the initializer for `s` is nullable but the target type is
//!   non-nullable (§7)" — so the substituted result type really is the nullable `int?` and not
//!   `int`. With the ARGUMENT made non-nullable (`var n: int := 0;`) the program compiles and
//!   prints NOTHING, because `s` then holds `0` and not `null` — so the nullability of the argument
//!   is load-bearing too, and the row does not rest on a spelling the compiler happens to accept.
//!   The narrowed twin, where the argument's static type is the NON-nullable type, is s22_6_9900.
module Conf;
// trace: §22.6 (spec line 4901): "The argument's static type is its type at the call". The read of
// n is not a narrowed read, so the type at the call is the declared `int?`. §14.5 phase 1 (spec
// lines 2761-2762): "a parameter type that is a bare type parameter `X` binds `X` to the argument's
// static type" — the parameter is a bare `T`, so `T` is `int?` and the declared result type `T` is
// `int?`. The target `var s: int?` is exact and holds the `null` the argument carried. The program
// prints null.
public class S
  public static method Same<T>(x: T): T return x; end Same;
end S;
public class Program
  public static method Main(): int
    var n: int? := null;
    var s: int? := S.Same(n);
    if s is null then
      Console.WriteLine("null");
    end if;
    return 0;
  end Main;
end Program;
