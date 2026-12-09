//! case: s14_5_8903
//! doc: spec
//! section: 14.5
//! title: a class-level T fixed by the receiver's explicit type argument
//!   closes a lambda position
//! rule: Inference covers **method-level** type parameters only.
//! cites: 14.5, 14.1
//! expect: run
//! output: 7
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_classT_in_return). Pins #10073's lambda-inference
//!   order; the fix is on r30-c1.
module Conf;
// trace: Box<int> fixes T := int, so the first lambda's position T is the closed type int; only R is inferred (annotated r: int, x := 3 give R := int) and f's return int equals T. Run computes g(f(3)): f(3) = 6, g(6) = (6 + 1).ToString() = "7".

public class Box<T>
  public static method Run<R>(g: (T) -> string, f: (R) -> T, x: R): string
    return g(f(x));
  end Run;
end Box;

public class Program
  public static method Main()
    Console.WriteLine(Box<int>.Run(lambda(t) => (t + 1).ToString(), lambda(r: int) => r * 2, 3));
  end Main;
end Program;
