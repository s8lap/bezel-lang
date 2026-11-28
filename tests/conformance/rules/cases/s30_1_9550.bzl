//! case: s30_1_9550
//! doc: spec
//! section: 30.1
//! title: an async method returns a string local by name after an await while a branch lambda
//!   captures it
//! rule: a result of type T, with no transferable ownership obligation on the awaiter
//! cites: 28.9, 27.5
//! expect: run
//! output: abcx
//!   1262
//! issue: 9727
//! notes: Harvested from the #9726 / #9727 review (r43-rev-c194-9726, probe
//!   n1_async_return_inside_lambda_branch_after_await). Hand trace: Use(p, 3) returns t = p
//!   + "x"; every other n falls to "none" (4 characters, the lambda's length is never above
//!   100). Use("abc", 3) prints abcx; the 300 calls sum to the printed total (computed by an
//!   independent model of the program). The base crashes on this program.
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
    if n > 1 then
      var f := lambda() => t.Length;
      var w := await Tick();
      if n = 3 then return t; end if;
      if f() > 100 then return "big"; end if;
    end if;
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
