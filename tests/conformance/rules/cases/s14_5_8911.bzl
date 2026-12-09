//! case: s14_5_8911
//! doc: spec
//! section: 14.5
//! title: caller type parameters declared in swapped order do not confuse
//!   inference of the callee's R
//! rule: Each argument whose type is self-determined — every
//!   non-function-typed argument, a function-typed *value*, and a lambda's
//!   **annotated** parameter types — is unified structurally against its
//!   parameter type
//! cites: 14.5
//! expect: run
//! output: s
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_swapped_names). Pins #10073's lambda-inference
//!   order; the fix is on r30-c1. Rewritten from the reviewer's fixture (it
//!   called ToString on a type-parameter value); the lambda body returns a
//!   literal instead.
module Conf;
// trace: In Outer, the plain argument a : Outer's T binds Run's R := Outer's T, and x : Outer's R binds Run's T := Outer's R in phase 1, before any lambda is typed. The first lambda's position R is therefore closed. The second lambda's v : Outer's R, f(v) : Outer's T equals Run's R. In Main, Outer's T := int (a := 7) and R := int (annotation, x := 3). Run returns g(f(3)) = "s".

public class G
  public static method Run<T, R>(a: R, g: (R) -> string, f: (T) -> R, x: T): string
    return g(f(x));
  end Run;
  public static method Outer<R, T>(a: T, f: (R) -> T, x: R): string
    return Run(a, lambda(r) => "s", lambda(v) => f(v), x);
  end Outer;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Outer(7, lambda(v: int) => v + 1, 3));
  end Main;
end Program;
