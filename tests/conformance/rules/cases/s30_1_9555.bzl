//! case: s30_1_9555
//! doc: spec
//! section: 30.1
//! title: an async method returns a string local by name from inside a loop with an await per
//!   pass
//! rule: a result of type T, with no transferable ownership obligation on the awaiter
//! cites: 28.9, 27.5
//! expect: run
//! output: abcx
//!   1384
//! issue: 9726
//! notes: Harvested from the #9726 / #9727 review (r43-rev-c194-9726, probe
//!   a7_async_loop_await_return). Hand trace: n = 3, 4 and 5 return on pass 0, 1 and 2;
//!   every other n falls out of the loop. LEAK-ONLY: green on the base (the leak is not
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
    for var i in 0 ..< 3 do
      var w := await Tick();
      if n = i + 3 then return s; end if;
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
