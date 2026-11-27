//! case: s27_5_9824
//! doc: spec
//! section: 27.5
//! title: a closure returned under an `if` in an async method is released once
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9, 30.1
//! expect: run
//! stdout: 350
//! notes: Harvested from the #9674 review (r43-rev-c170-9674, probe p13_async). A closure local
//!   that is returned only under a branch must still be released exactly once on every
//!   exit (28.9: every class value is freed at a statically known point). Leak-only on the
//!   base (output unchanged); it guards the new release arming against a double release or
//!   an early free. Trace: n = 1 returns the closure (len("k1") + 5 = 7), other values a
//!   zero closure: 50 * 7 = 350.
module Conf;
import System;
import System.Threading.Tasks;
public class Program
  public static async method Use(n: int): Task<() -> int>
    var s := "k" + n.ToString();
    var f := lambda() => s.Length + 5;
    if n = 1 then
      return f;
    end if;
    return lambda() => 0;
  end Use;
  public static async method Main(): Task<int>
    var total := 0;
    for var j in 0 ..< 200 do
      var f := await Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
