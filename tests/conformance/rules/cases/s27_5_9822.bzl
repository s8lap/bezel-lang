//! case: s27_5_9822
//! doc: spec
//! section: 27.5
//! title: a closure local is released on the throw path and the early-return path
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9, 31.2
//! expect: run
//! stdout: 50350
//! notes: Harvested from the #9674 review (r43-rev-c170-9674, probe q01_throw_path). A closure
//!   local that is returned only under a branch must still be released exactly once on
//!   every exit (28.9: every class value is freed at a statically known point). Leak-only
//!   on the base (output unchanged); it guards the new release arming against a double
//!   release or an early free. Trace: n = 1 returns the closure (7), n = 2 throws (+1000
//!   in the caller's catch), n = 0 and 3 give 0: 1007 per cycle, 50 cycles: 50350.
module Conf;
import System;
public class Program

  public static method Apply(g: () -> int): int
    return g() + 1;
  end Apply;
  public static method Use(n: int): () -> int
    var s := "k" + n.ToString();
    var f := lambda() => s.Length + 5;
    if n = 1 then
      return f;
    end if;
    if n = 2 then
      throw new Exception("x");
    end if;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      try
        var f := Use(j mod 4);
        total := total + f();
      catch
        Exception => total := total + 1000;
      end try;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
