//! case: s27_5_9821
//! doc: spec
//! section: 27.5
//! title: a closure returned from a `case` arm is still released once
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9, 19.2
//! expect: run
//! stdout: 700
//! notes: Harvested from the #9674 review (r43-rev-c170-9674, probe p06_case_arm_return). A
//!   closure local that is returned only under a branch must still be released exactly
//!   once on every exit (28.9: every class value is freed at a statically known point).
//!   Leak-only on the base (output unchanged); it guards the new release arming against a
//!   double release or an early free. Trace: s = "k" + n has length 2, the closure gives 2
//!   + 5 = 7 for n = 1, 2 and 0 otherwise: 14 per cycle, 50 cycles: 700.
module Conf;
import System;
import System.Threading.Tasks;
public class Program

  public static method Use(n: int): () -> int
    var s := "k" + n.ToString();
    var f := lambda() => s.Length + 5;
    case n of
      1 => do return f; end,
      2 => do return f; end,
      _ => ()
    end case;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
