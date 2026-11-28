//! case: s27_5_9590
//! doc: spec
//! section: 27.5
//! title: a closure local captured only after two early returns keeps its value for the later capturers
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted (below).
//! cites: 28.9
//! expect: run
//! stdout: 11450
//! issue: 9740
//! notes: Harvested from the #9747 review (r43-rev-c206-9747, probe a2). The closure local r is declared before
//!   two early returns and captured by w only after them. Hand trace over n = j mod 4: n = 0 returns 7, n = 1
//!   returns 8; for n = 2, 3 x = r() + w() = 2(n + 1) + 100, 106 and 108. 7 + 8 + 106 + 108 = 229 per cycle of 4,
//!   50 cycles: 11450. Output-only row: the base prints the same value, since the defect is a leak of the closure
//!   object that the corpus runner cannot see (it has no sanitizer leg); the row pins that the path runs and the
//!   captured values stay intact.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    if n = 0 then
      return lambda() => 7;
    end if;
    if n = 1 then
      return lambda() => 8;
    end if;
    var w := lambda() => r() + 100;
    var x := r() + w();
    return lambda() => x;
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
