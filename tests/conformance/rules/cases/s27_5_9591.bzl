//! case: s27_5_9591
//! doc: spec
//! section: 27.5
//! title: a closure local captured on one path and returned past on another keeps its value
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted (below).
//! cites: 28.9
//! expect: run
//! stdout: 20850
//! issue: 9740
//! notes: Harvested from the #9747 review (r43-rev-c206-9747, probe q02). The capture of r by w happens before the
//!   early return; the later return of a lambda over x reads the variable the arm may or may not have updated
//!   (27.5: a modification of a captured variable is visible outside). Hand trace over n = j mod 4: x = w() = (n +
//!   1) + 100; n = 2 returns it unchanged: 103; otherwise x := x + r() adds n + 1: 102 for n = 0, 104 for n = 1,
//!   108 for n = 3. 102 + 104 + 103 + 108 = 417 per cycle of 4, 50 cycles: 20850. Output-only row: the base prints
//!   the same value, since the defect is a leak of the closure object that the corpus runner cannot see (it has no
//!   sanitizer leg); the row pins that the path runs and the captured values stay intact.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    var x := w();
    if n = 2 then
      return lambda() => x;
    end if;
    x := x + r();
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
