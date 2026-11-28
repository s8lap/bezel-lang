//! case: s27_5_9556
//! doc: spec
//! section: 27.5
//! title: a string local captured by two lambdas is returned by name from several paths
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 28.9
//! expect: run
//! output: abcx
//!   1609
//! issue: 9727
//! notes: Harvested from the #9726 / #9727 review (r43-rev-c194-9726, probe c1_two_lambdas_case).
//!   Hand trace: n = 3 and n = 6 return t; n = 5 returns t followed by g(), which is the
//!   length of t plus 1; every other n returns "none" followed by the length of t.
//!   LEAK-ONLY: green on the base (the leak is not visible in stdout).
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
    var g := lambda() => t.Length + 1;
    case n of
      3 => do return t; end,
      5 => do return t + g().ToString(); end,
      _ => Apply(f)
    end case;
    if n = 6 then return t; end if;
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
