//! case: s27_5_9594
//! doc: spec
//! section: 27.5
//! title: a closure local abandoned by a throw before its capture leaves the caller's total intact
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted (below).
//! cites: 28.9, 31.2
//! expect: run
//! stdout: 15950
//! issue: 9740
//! notes: Harvested from the #9747 review (r43-rev-c206-9747, probe c2_throw_before). The closure local r is
//!   declared before a throw that leaves the method with no capture. Hand trace over n = j mod 4: n = 0 throws and
//!   the catch adds 1; otherwise x = r() + w() = 2(n + 1) + 100: 104, 106, 108. 1 + 104 + 106 + 108 = 319 per
//!   cycle of 4, 50 cycles: 15950. Output-only row: the base prints the same value, since the defect is a leak of
//!   the closure object that the corpus runner cannot see (it has no sanitizer leg); the row pins that the path
//!   runs and the captured values stay intact.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    if n = 0 then
      throw new InvalidOperationException("boom");
    end if;
    var w := lambda() => r() + 100;
    var x := r() + w();
    return lambda() => x;
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      try
        var f := Use(j mod 4);
        total := total + f();
      catch InvalidOperationException => total := total + 1;
      end try;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
