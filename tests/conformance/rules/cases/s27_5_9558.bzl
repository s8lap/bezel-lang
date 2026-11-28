//! case: s27_5_9558
//! doc: spec
//! section: 27.5
//! title: a string local captured by a lambda is returned by name from a `try` body and from its
//!   `catch`
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 28.9
//! expect: run
//! output: abcx
//!   1548
//! issue: 9727
//! notes: Harvested from the #9726 / #9727 review (r43-rev-c194-9726, probe
//!   n8_sync_try_catch_return_captured). Hand trace: n = 3 returns t from the try body, n =
//!   4 throws and returns t from the catch; every other n returns "none" followed by the
//!   length of t. LEAK-ONLY: green on the base (the leak is not visible in stdout).
module Conf;

public class Program
  public static method Apply(g: () -> int): int
    return g();
  end Apply;

  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static method Use(p: string, n: int): string
    var t := p + "x";
    var f := lambda() => t.Length;
    try
      if n = 4 then throw new Exception("e"); end if;
      if n = 3 then return t; end if;
    catch
      Exception => do return t; end
    end try;
    return "none" + f().ToString();
  end Use;

  public static method Main()
    Console.WriteLine(Use("abc", 3));
    var total := 0;
    for var j in 0 ..< 300 do
      total := total + Use("pp" + j.ToString(), j mod 8).Length;
    end for;
    Console.WriteLine($"{total}");
  end Main;
end Program;
