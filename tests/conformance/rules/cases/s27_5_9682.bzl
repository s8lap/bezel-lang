//! case: s27_5_9682
//! doc: spec
//! section: 27.5
//! title: an async body whose awaited call throws before a closure capture re-raises; the others return values
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted (below).
//! cites: 27.5, 28.9, 30.1, 31.2
//! expect: run
//! output: EEEEEEEEEEEEEEEEEEEEEEEEE825
//! issue: 9788
//! notes: Harvested from the #9788 review (r43-rev-c227-9788, probe r08). Tick(n) throws for n = 2 so the body
//!   exits by exception after r is formed and before g is captured. A faulted task's Result read re-
//!   raises the exception (spec 30.1 / 30.3). Leak-only on the base (stdout is identical). Each throwing
//!   call prints one E (Console.Write), the total follows on the same line.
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
    if n = 0 then
      return 5;
    end if;
    var t := await Tick(n);
    var g := lambda() => r() + 10;
    return g() + t;
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 100 do
      try
        total := total + Use(j mod 4).Result;
      catch
        InvalidOperationException => Console.Write("E"),
      end try;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
