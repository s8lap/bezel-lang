//! case: s27_5_9684
//! doc: spec
//! section: 27.5
//! title: an async lambda body with an early return before a closure capture returns the right values
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted (below).
//! cites: 27.5, 28.9, 30.1
//! expect: run
//! output: 1175
//! issue: 9788
//! notes: Harvested from the #9788 review (r43-rev-c227-9788, probe r21). The early return and the capture sit
//!   in an `async lambda` body instead of an async method. Leak-only on the base (stdout identical).
module Conf;

public class Program
  public static async method Tick(k: int): Task<int>
    if k = 2 then
      throw new InvalidOperationException("x");
    end if;
    return 1;
  end Tick;

  public static async method Use(n: int): Task<int>
    var f := async lambda(m: int): Task<int> => do
      var r := lambda() => m + 1;
      if m = 0 then
        return 5;
      end if;
      var t := await Tick(1);
      var g := lambda() => r() + 10;
      return g() + t;
    end;
    return await f(n);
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
