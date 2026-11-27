//! case: s27_5_9823
//! doc: spec
//! section: 27.5
//! title: a closure returned from a `catch` handler is released once
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9, 31.2
//! expect: run
//! stdout: 350
//! notes: Harvested from the #9674 review (r43-rev-c170-9674, probe q02_return_in_catch). A
//!   closure local that is returned only under a branch must still be released exactly
//!   once on every exit (28.9: every class value is freed at a statically known point).
//!   Leak-only on the base (output unchanged); it guards the new release arming against a
//!   double release or an early free. Trace: n = 2 throws inside the try and the handler
//!   returns the closure (7); the other values return a zero closure: 50 * 7 = 350.
module Conf;
import System;
public class Program

  public static method Apply(g: () -> int): int
    return g() + 1;
  end Apply;
  public static method Use(n: int): () -> int
    var s := "k" + n.ToString();
    var f := lambda() => s.Length + 5;
    try
      if n = 2 then
        throw new Exception("x");
      end if;
    catch
      Exception => return f;
    end try;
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
