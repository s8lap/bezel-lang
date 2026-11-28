//! case: s27_5_9683
//! doc: spec
//! section: 27.5
//! title: an iterator body that throws after a closure capture keeps the values yielded before the throw
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted (below).
//! cites: 27.5, 28.9, 29.7, 31.2
//! expect: run
//! output: EEEEEEEEEEEEEEEEEEEEEEEEE1625
//! issue: 9788
//! notes: Harvested from the #9788 review (r43-rev-c227-9788, probe j07). The iterator captures g, yields g(),
//!   then for n = 2 throws between yields; the throw escapes the for loop and is caught in Main. Leak-
//!   only on the base (stdout identical). Each throw prints one E before the total.
module Conf;

public class Program
  public static method Gen(n: int): IEnumerable<int>
    var r := lambda() => n + 1;
    if n = 0 then
      yield break;
    end if;
    var g := lambda() => r() + 10;
    yield return g();
    if n = 2 then
      throw new InvalidOperationException("x");
    end if;
    yield return g();
  end Gen;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 100 do
      try
        for var v in Gen(j mod 4) do
          total := total + v;
        end for;
      catch
        InvalidOperationException => Console.Write("E"),
      end try;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
