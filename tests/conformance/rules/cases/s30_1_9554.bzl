//! case: s30_1_9554
//! doc: spec
//! section: 30.1
//! title: an async method returns a string local by name from a nested await-bearing arm of each
//!   branch
//! rule: a result of type T, with no transferable ownership obligation on the awaiter
//! cites: 28.9, 27.5
//! expect: run
//! output: abcx
//!   1571
//! issue: 9726
//! notes: Harvested from the #9726 / #9727 review (r43-rev-c194-9726, probe
//!   a1_async_nested_await_each_arm). Hand trace: n = 0, 2 and 3 return s; n = 1 falls to
//!   the end, and n = 4..7 pass the inner `n = 3` test and fall to the end too, returning
//!   "none" followed by the length of s. LEAK-ONLY: green on the base (the leak is not
//!   visible in stdout).
module Conf;

public class Program
  public static method Apply(g: () -> int): int
    return g();
  end Apply;

  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Use(p: string, n: int): Task<string>
    var s := p + "x";
    if n > 1 then
      var w := await Tick();
      if n > 2 then
        var w2 := await Tick();
        if n = 3 then return s; end if;
      else
        if n = 2 then return s; end if;
      end if;
    else
      var w3 := await Tick();
      if n = 0 then return s; end if;
    end if;
    return "none" + s.Length.ToString();
  end Use;

  public static method Main()
    Console.WriteLine(Use("abc", 3).Result);
    var total := 0;
    for var j in 0 ..< 300 do
      total := total + Use("pp" + j.ToString(), j mod 8).Result.Length;
    end for;
    Console.WriteLine($"{total}");
  end Main;
end Program;
