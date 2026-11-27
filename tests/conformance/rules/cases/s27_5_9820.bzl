//! case: s27_5_9820
//! doc: spec
//! section: 27.5
//! title: a closure returned under an `if` inside `try` is still released once
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9, 31.2
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9674 review (r43-rev-c170-9674, probe p02_try_return). A closure
//!   local that is returned only under a branch must still be released exactly once on
//!   every exit (28.9: every class value is freed at a statically known point). Leak-only
//!   on the base (output unchanged); it guards the new release arming against a double
//!   release or an early free. Trace: per cycle of n = 0..3 the returned closure gives 3,
//!   4, 5 and 0 (len(s) + i); 50 cycles: 600.
module Conf;
import System;
import System.Threading.Tasks;
public class Program

  public static method Use(n: int): () -> int
    for var i in 0 ..< 3 do
      var s := "k" + i.ToString() + n.ToString();
      var f := lambda() => s.Length + i;
      try
        if i = n then
          return f;
        end if;
      catch
        Exception => return lambda() => 2;
      end try;
    end for;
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
