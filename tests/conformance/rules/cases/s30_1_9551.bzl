//! case: s30_1_9551
//! doc: spec
//! section: 30.1
//! title: an async method returns a string local by name after an await in a loop with a per-pass
//!   lambda
//! rule: a result of type T, with no transferable ownership obligation on the awaiter
//! cites: 28.9, 27.5
//! expect: run
//! output: abcx
//!   1323
//! issue: 9727
//! notes: Harvested from the #9726 / #9727 review (r43-rev-c194-9726, probe
//!   n4_async_lambda_in_loop_await). Hand trace: n = 3 returns on pass 0, n = 4 on pass 1;
//!   every other n finishes the loop and returns "none". The base crashes on this program.
module Conf;

public class Program
  public static method Apply(g: () -> int): int
    return g();
  end Apply;

  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Use(p: string, n: int): Task<string>
    var t := p + "x";
    for var i in 0 ..< 2 do
      var f := lambda() => t.Length + i;
      var w := await Tick();
      if n = 3 + i then return t; end if;
      if f() > 100 then return "big"; end if;
    end for;
    return "none";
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
