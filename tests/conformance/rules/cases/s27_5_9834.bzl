//! case: s27_5_9834
//! doc: spec
//! section: 27.5
//! title: a closure local returned on both an early path and the final path reads its capture
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 500
//! notes: Harvested from the #9704 (r43-rev-c175-9704) review (probes c07, c08, c09, c16, c17).
//!   The base-green boundary of the #9704 rows: the early path returns the same local the
//!   final path returns, so there is nothing for the early exit to release twice. Trace: n
//!   + 1 over n = 0..3 is 10 per four calls, so 500. Measured on the parent of the #9704
//!   fix: green there too, a boundary row that guards against regression.
module Conf;
import System;
public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    if n = 3 then
      return r;
    end if;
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
