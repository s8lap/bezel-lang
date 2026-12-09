//! case: s14_5_8901
//! doc: spec
//! section: 14.5
//! title: an annotated lambda parameter binds R in phase 1, so the lambda
//!   over R written first is closed
//! rule: Each argument whose type is self-determined — every
//!   non-function-typed argument, a function-typed *value*, and a lambda's
//!   **annotated** parameter types — is unified structurally against its
//!   parameter type
//! cites: 14.5
//! expect: run
//! output: 31
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_annotated). Pins #10073's lambda-inference order;
//!   the fix is on r30-c1.
module Conf;
// trace: r: int is annotated, so phase 1 binds R := int (and x := 3 binds T := int) before any lambda is typed. In phase 2 the first lambda's position R is closed (int), the second's T is closed (int) and its return int agrees with R. Run computes g(f(3)): f(3) = 30, g(30) = (30 + 1).ToString() = "31".

public class G
  public static method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
    return g(f(x));
  end Run;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Run(lambda(r: int) => (r + 1).ToString(), lambda(v) => v * 10, 3));
  end Main;
end Program;
