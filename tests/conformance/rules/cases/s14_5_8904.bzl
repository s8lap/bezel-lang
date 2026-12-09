//! case: s14_5_8904
//! doc: spec
//! section: 14.5
//! title: a plain argument written after the lambda still binds R in phase
//!   1, closing the lambda
//! rule: Each argument whose type is self-determined — every
//!   non-function-typed argument, a function-typed *value*, and a lambda's
//!   **annotated** parameter types — is unified structurally against its
//!   parameter type
//! cites: 14.5
//! expect: run
//! output: 315
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_closed_by_later_plain_arg). Pins #10073's
//!   lambda-inference order; the fix is on r30-c1.
module Conf;
// trace: Phase 1 unifies every self-determined argument before any lambda: y := 4 binds R := int and x := 3 binds T := int. In phase 2 the first lambda's position R is therefore closed and r: int. g(f(3)) = g(30) = "31" and g(4) = "5", concatenated "315".

public class G
  public static method Run<T, R>(g: (R) -> string, y: R, f: (T) -> R, x: T): string
    return g(f(x)) + g(y);
  end Run;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Run(lambda(r) => (r + 1).ToString(), 4, lambda(v) => v * 10, 3));
  end Main;
end Program;
