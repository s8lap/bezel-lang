//! case: s30_1_9553
//! doc: spec
//! section: 30.1
//! title: an async lambda body returns a string local by name after an await with a branch lambda
//!   capturing it
//! rule: a result of type T, with no transferable ownership obligation on the awaiter
//! cites: 28.9, 27.5
//! expect: run
//! output: abcx
//!   1262
//! issue: 9727
//! notes: Harvested from the #9726 / #9727 review (r43-rev-c194-9726, probe
//!   n2_async_lambda_body_lambda_in_branch_await). Hand trace: only k = 3 returns s; every
//!   other k returns "none". Use wraps the async lambda's result with .Result. The base
//!   crashes on this program.
module Conf;

public class Program
  public static method Apply(g: () -> int): int
    return g();
  end Apply;

  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static method Use(p: string, n: int): string
    var f: (string, int) -> Task<string> := async lambda(q: string, k: int) => do
      var s := q + "x";
      if k > 1 then
        var g := lambda() => s.Length;
        var w := await Tick();
        if k = 3 then return s; end if;
        if g() > 100 then return "big"; end if;
      end if;
      return "none";
    end;
    return f(p, n).Result;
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
