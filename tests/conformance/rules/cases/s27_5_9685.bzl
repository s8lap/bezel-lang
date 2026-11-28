//! case: s27_5_9685
//! doc: spec
//! section: 27.5
//! title: an async body whose try/finally exits early before a closure capture returns the right values
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted (below).
//! cites: 27.5, 28.9, 31.2
//! expect: run
//! output: 1175
//! issue: 9788
//! notes: Harvested from the #9788 review (r43-rev-c227-9788, probe r04). The return inside the try runs the
//!   finally before leaving lexically ahead of the capture g. Leak-only on the base (stdout identical).
//!   The finally prints the empty string, so stdout carries only the total.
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
    var t := 0;
    try
      if n = 0 then
        return 5;
      end if;
      t := await Tick(1);
    finally
      Console.Write("");
    end try;
    var g := lambda() => r() + 10;
    return g() + t;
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
