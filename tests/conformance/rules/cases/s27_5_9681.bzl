//! case: s27_5_9681
//! doc: spec
//! section: 27.5
//! title: an iterator yield-breaks before a loop's closure capture on a pass after an earlier pass captured
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted (below).
//! cites: 27.5, 28.9, 29.7
//! expect: run
//! output: 600
//! issue: 9788
//! notes: Harvested from the #9788 review (r43-rev-c227-9788, probe j01). Iterator twin of s27_5_9680: `yield
//!   break` leaves lexically before the in-loop capture g on the pass where k = n. Leak-only on the base
//!   (stdout is identical), so this row pins the yielded values.
module Conf;

public class Program
  public static method Gen(n: int): IEnumerable<int>
    var r := lambda() => n + 1;
    for var k in 0 ..< 3 do
      if k = n then
        yield break;
      end if;
      var g := lambda() => r() + k;
      yield return g();
    end for;
  end Gen;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 100 do
      for var v in Gen(j mod 4) do
        total := total + v;
      end for;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
