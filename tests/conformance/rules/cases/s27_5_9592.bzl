//! case: s27_5_9592
//! doc: spec
//! section: 27.5
//! title: a closure local declared with an explicit function type keeps its value past an early return
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted (below).
//! cites: 28.9
//! expect: run
//! stdout: 16250
//! issue: 9740
//! notes: Harvested from the #9747 review (r43-rev-c206-9747, probe q28). The typed spelling of the declaration
//!   `var r: () -> int := lambda ...` is the same closure local as the inferred spelling. Hand trace over n = j
//!   mod 4: n = 0 returns 7; otherwise x = r() + w() = 2(n + 1) + 100: 104, 106, 108. 7 + 104 + 106 + 108 = 325
//!   per cycle of 4, 50 cycles: 16250. Output-only row: the base prints the same value, since the defect is a leak
//!   of the closure object that the corpus runner cannot see (it has no sanitizer leg); the row pins that the path
//!   runs and the captured values stay intact.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r: () -> int := lambda() => n + 1;
    if n = 0 then
      return lambda() => 7;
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
