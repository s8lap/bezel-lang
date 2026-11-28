//! case: s27_5_9832
//! doc: spec
//! section: 27.5
//! title: a closure local returned after an early return inside a case still reads its capture
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 750
//! notes: Harvested from the #9704 (r43-rev-c175-9704) review (probes c07, c08, c09, c16, c17).
//!   Same value structure as the try/finally row: the case arm for n = 3 returns the
//!   constant closure, every other n falls out of the case and returns r. Trace: 1 + 2 + 3
//!   + 9 = 15 per four calls, so 750. Measured on the parent of the #9704 fix: same stdout
//!   and exit code there, so this row is leak-only on the base (a corpus run row cannot
//!   see a leak) and guards against a double release or early free.
module Conf;
import System;
public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var cnt := 0;
    case n of
      3 => do return lambda() => 9; end,
      _ => do cnt := cnt + 1; end
    end case;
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
