//! case: s30_1_9552
//! doc: spec
//! section: 30.1
//! title: an async method with two branch lambdas capturing a string local returns it by name
//!   after an await
//! rule: a result of type T, with no transferable ownership obligation on the awaiter
//! cites: 28.9, 27.5
//! expect: run
//! output: abcx
//!   1262
//! issue: 9727
//! notes: Harvested from the #9726 / #9727 review (r43-rev-c194-9726, probe
//!   a4_async_lambda_in_branch_await_two_lambdas). Hand trace: f() + g() is at most 2 * 7 +
//!   2, never above 100, so only n = 3 returns t; n = 6 and 7 pass the awaiting branch and
//!   then return "none". The base crashes on this program.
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
    if n > 5 then
      var f := lambda() => t.Length;
      var g := lambda() => t.Length + 2;
      var w := await Tick();
      if f() + g() > 100 then return t; end if;
    end if;
    if n = 3 then return t; end if;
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
