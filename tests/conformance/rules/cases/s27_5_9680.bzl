//! case: s27_5_9680
//! doc: spec
//! section: 27.5
//! title: an async body returns before a loop's closure capture on a pass after an earlier pass captured
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted (below).
//! cites: 27.5, 28.9, 30.1
//! expect: run
//! output: 8150
//! issue: 9788
//! notes: Harvested from the #9788 review (r43-rev-c227-9788, probe r02). The closure local r is formed before
//!   the loop; the loop body captures t into g each pass and `return s + 100` leaves lexically before
//!   that capture on the pass where k = n. Stdout is the same on the base: the fix is a release (leak)
//!   fix, so this row pins the value only (leak-only). Value: Use(n) with r = n+1, g = r + 1 per pass.
module Conf;

public class Program
  public static async method Tick(k: int): Task<int>
    if k = 2 then
      throw new InvalidOperationException("x");
    end if;
    return 1;
  end Tick;

  public static async method Use(n: int): Task<int>
    var r := lambda() => n + 1;
    var s := 0;
    for var k in 0 ..< 3 do
      if k = n then
        return s + 100;
      end if;
      var t := await Tick(1);
      var g := lambda() => r() + t;
      s := s + g();
    end for;
    return s;
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 100 do
      total := total + Use(j mod 4).Result;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
