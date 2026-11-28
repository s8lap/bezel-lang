//! case: s27_5_9538
//! doc: spec
//! section: 27.5
//! title: a closure over a closure local stored in a caller's holder is callable after the frame throws
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 31.2
//! expect: run
//! stdout: 2300
//! issue: 9736
//! notes: Harvested from the #9736 review (probe r37; use-after-free on the pre-fix base). The closure stored in the caller's h keeps r, a captured
//!   variable, alive after Use's frame is gone. n = 0, 2, 3 return a + r() = 2n + 9 = 9, 13, 15; n = 1 throws, and the catch calls h.F() = r() + 7 = 2 + 7 = 9.
//!   50 x (9 + 9 + 13 + 15) = 2300.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): int
    var r := lambda() => n + 1;
    h.F := lambda() => r() + 7;
    var a := h.F();
    if n = 1 then
      throw new InvalidOperationException("boom");
    end if;
    h.F := lambda() => n;
    return a + r();
  end Use;

  public static method Main()
    var total := 0;
    var h := new Holder();
    for var j in 0 ..< 200 do
      try
        total := total + Use(j mod 4, h);
      catch
        InvalidOperationException => do total := total + h.F(); end,
      end try;
      h.F := lambda() => 0;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
