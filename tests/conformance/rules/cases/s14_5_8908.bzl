//! case: s14_5_8908
//! doc: spec
//! section: 14.5
//! title: a caller sharing the names T and R with the callee finds the
//!   callee's second lambda closed
//! rule: A later function-typed argument may use bindings an earlier one
//!   produced.
//! cites: 14.5
//! expect: run
//! output: 30!
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_nested_samenames). Pins #10073's lambda-inference
//!   order; the fix is on r30-c1. Accepting twin of s14_5_8912.
module Conf;
// trace: Inside Wrap the call to Run has x : Wrap's T, so Run's T := Wrap's T. The first lambda's return f(v) has Wrap's R and binds Run's R := Wrap's R, so the second lambda's position is closed. In Main, Wrap's T := int and R := int by the annotations; Wrap returns g(f(3)) + "!" = (30).ToString() + "!" = "30!".

public class G
  public static method Run<T, R>(f: (T) -> R, g: (R) -> string, x: T): string
    return g(f(x));
  end Run;
  public static method Wrap<T, R>(f: (T) -> R, g: (R) -> string, x: T): string
    return Run(lambda(v) => f(v), lambda(r) => g(r) + "!", x);
  end Wrap;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Wrap(lambda(v: int) => v * 10, lambda(r: int) => r.ToString(), 3));
  end Main;
end Program;
