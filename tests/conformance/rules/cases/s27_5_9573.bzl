//! case: s27_5_9573
//! doc: spec
//! section: 27.5
//! title: an `out var` written by a lambda in a nested async loop with an await shows every write
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 22.3, 22.4, 29.3, 30.1
//! expect: run
//! stdout: 7050
//! issue: 9742
//! notes: Harvested from the #9742 review (r43-rev-c197ff-9742, probe a_q2). The inline `out var`
//!   variable g is captured by a lambda inside a loop of a state-machine method; the lambda
//!   and the method must see one variable, so each read gives the latest value. L(n) is the
//!   length of "s" plus the digits of n; over n in 0..199 the L(n) add to 690. Hand trace:
//!   the four lambda calls each append x and return L(n) + 1, +2, +3, +4; the four awaits
//!   add 4; r = 4 L(n) + 14; the return adds L(n) + 4: 5 L(n) + 18 per n; 5 * 690 + 200 * 18
//!   = 7050.
module Conf;

public class Program
  public static method FreshS(out x: string, n: int)
    x := $"s{n}";
  end FreshS;

  public static method Bump(ref x: string)
    x := x + "!";
  end Bump;

  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Use(n: int): Task<int>
    var r := 0;
    Program.FreshS(out var g, n);
    for var j in 0 ..< 2 do
      for var q in 0 ..< 2 do
        var k := lambda() => do g := g + "x"; return g.Length; end;
        r := r + k() + await Program.Tick();
      end for;
    end for;
    return r + g.Length;
  end Use;

  public static method Main()
    var sum := 0;
    for var i in 0 ..< 200 do
      sum := sum + Program.Use(i).Result;
    end for;
    Console.WriteLine(sum);
  end Main;
end Program;
