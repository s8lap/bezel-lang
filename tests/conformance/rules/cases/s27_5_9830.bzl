//! case: s27_5_9830
//! doc: spec
//! section: 27.5
//! title: a closure local returned after an early return inside try/finally still reads its
//!   capture
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 750
//! notes: Harvested from the #9704 (r43-rev-c175-9704) review (probes c07, c08, c09, c16, c17).
//!   The closure r captures the parameter n; Use returns the early closure for n = 3 and r
//!   otherwise, so each call hands back a closure that reads its own n (27.5). Trace: for
//!   n = 0, 1, 2 the value is n + 1 = 1, 2, 3 and for n = 3 it is 9, so 15 per four calls,
//!   and 200 calls give 50 * 15 = 750. Measured on the parent of the #9704 fix: same
//!   stdout and exit code there, so this row is leak-only on the base (a corpus run row
//!   cannot see a leak) and guards against a double release or early free.
module Conf;
import System;
public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var cnt := 0;
    try
      if n = 3 then
        return lambda() => 9;
      end if;
      cnt := 1;
    finally
      cnt := cnt + 1;
    end try;
    return r;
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
