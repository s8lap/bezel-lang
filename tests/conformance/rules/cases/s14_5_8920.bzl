//! case: s14_5_8920
//! doc: spec
//! section: 14.5
//! title: a two-parameter lambda is closed once an earlier lambda has bound
//!   R
//! rule: A later function-typed argument may use bindings an earlier one
//!   produced.
//! cites: 14.5
//! expect: run
//! output: 33
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_two_param_lambda_inorder). Pins #10073's
//!   lambda-inference order; the fix is on r30-c1. New in-order twin of
//!   s14_5_8919.
module Conf;
// trace: x := 3 binds T := int; the first lambda returns int and binds R := int; the second lambda's positions (T, R) = (int, int) are closed. Run returns g(3, f(3)) = g(3, 30) = (3 + 30).ToString() = "33".

public class G
  public static method Run<T, R>(f: (T) -> R, g: (T, R) -> string, x: T): string
    return g(x, f(x));
  end Run;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Run(lambda(v) => v * 10, lambda(t, r) => (t + r).ToString(), 3));
  end Main;
end Program;
