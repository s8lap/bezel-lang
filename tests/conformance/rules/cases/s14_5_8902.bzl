//! case: s14_5_8902
//! doc: spec
//! section: 14.5
//! title: inside a generic class its own type parameter T is not open at a
//!   lambda, whatever R's state
//! rule: Inference covers **method-level** type parameters only.
//! cites: 14.5, 27.4
//! expect: run
//! output: k3
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_classgeneric_inside). Pins #10073's
//!   lambda-inference order; the fix is on r30-c1. Rewritten from the
//!   reviewer's fixture (it read a T field inside a lambda); this one
//!   returns an int from the second lambda so no T value is copied out.
module Conf;
// trace: Only the method's own R is inferred (the quoted sentence); the receiver class's T is already fixed inside Box<T>'s body, so the first lambda's position (T) mentions no free type parameter and is closed at its turn even though R is bound only afterwards (r: int annotated, phase 1). Run returns g(t) + f(3).ToString() = "k" + "3" = "k3".

public class Box<T>
  public method Run<R>(g: (T) -> string, f: (R) -> int, x: R, t: T): string
    return g(t) + f(x).ToString();
  end Run;
  public method Go(t: T): string
    return Run(lambda(u) => "k", lambda(r: int) => r, 3, t);
  end Go;
end Box;

public class Program
  public static method Main()
    var b := new Box<int>();
    Console.WriteLine(b.Go(5));
  end Main;
end Program;
