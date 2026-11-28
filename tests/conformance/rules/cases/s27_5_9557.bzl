//! case: s27_5_9557
//! doc: spec
//! section: 27.5
//! title: a string local captured by a lambda is returned by name from inside a loop that uses
//!   `continue`
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 28.9
//! expect: run
//! output: abcx
//!   1548
//! issue: 9727
//! notes: Harvested from the #9726 / #9727 review (r43-rev-c194-9726, probe c8_loop_continue).
//!   Hand trace: pass 0 continues; pass 1 returns t when n = 2, pass 2 when n = 3; every
//!   other n returns "none" followed by the length of t. LEAK-ONLY: green on the base (the
//!   leak is not visible in stdout).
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
    for var i in 0 ..< 3 do
      if i = 0 then continue; end if;
      if n = i + 1 then return t; end if;
    end for;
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
