//! case: s14_5_8910
//! doc: spec
//! section: 14.5
//! title: a generic method's recursive call, with the binding lambda
//!   written first, is admitted
//! rule: A later function-typed argument may use bindings an earlier one
//!   produced.
//! cites: 14.5
//! expect: run
//! output: k1
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_recursion_inorder). Pins #10073's lambda-inference
//!   order; the fix is on r30-c1. Accepting twin of s14_5_8918.
module Conf;
// trace: Main: Run(n = 2) is not 0, so it calls Run with a new g that returns "k" + "2" and n = 1. That call is not 0 either, so it calls Run with a g returning "k" + "1" and n = 0, which returns g(f(3)) = "k1". In each recursive call the first lambda's return f(v) binds the callee's R := the caller's R, so the second lambda's position is closed. Output k1.

public class G
  public static method Run<T, R>(f: (T) -> R, g: (R) -> string, x: T, n: int): string
    if n = 0 then
      return g(f(x));
    end if;
    return Run(lambda(v) => f(v), lambda(r) => "k" + n.ToString(), x, n - 1);
  end Run;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Run(lambda(v) => v * 10, lambda(r) => "z", 3, 2));
  end Main;
end Program;
