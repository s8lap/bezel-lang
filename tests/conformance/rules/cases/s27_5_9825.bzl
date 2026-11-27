//! case: s27_5_9825
//! doc: spec
//! section: 27.5
//! title: a closure local of a lambda body returned under an `if` is released once
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9, 27.3
//! expect: run
//! stdout: 150
//! notes: Harvested from the #9674 review (r43-rev-c170-9674, probe q07_lambda_body_local). A
//!   closure local that is returned only under a branch must still be released exactly
//!   once on every exit (28.9: every class value is freed at a statically known point).
//!   Leak-only on the base (output unchanged); it guards the new release arming against a
//!   double release or an early free. Trace: k = 1 returns h = len("z1") + 1 = 3, other
//!   values 0: 50 * 3 = 150.
module Conf;
import System;
public class Program
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var outer := lambda(k: int) => do
        var s := "z" + k.ToString();
        var h := lambda() => s.Length + k;
        if k = 1 then
          return h;
        end if;
        return lambda() => 0;
      end;
      var f := outer(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
