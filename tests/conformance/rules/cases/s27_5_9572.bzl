//! case: s27_5_9572
//! doc: spec
//! section: 27.5
//! title: an `out var` passed by `ref` before a lambda captures it in an async loop reads the
//!   latest value
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 22.3, 22.4, 29.3, 30.1
//! expect: run
//! stdout: 5160
//! issue: 9742
//! notes: Harvested from the #9742 review (r43-rev-c197ff-9742, probe a_p7). The inline `out var`
//!   variable g is captured by a lambda inside a loop of a state-machine method; the lambda
//!   and the method must see one variable, so each read gives the latest value. L(n) is the
//!   length of "s" plus the digits of n; over n in 0..199 the L(n) add to 690. Hand trace:
//!   pass j appends one !, so k() reads L(n) + j + 1 and r adds 1 + L(n) + j + 1 per pass: 3
//!   + 3 L(n) + 6; the return adds L(n) + 3: 12 + 4 L(n) per n; 200 * 12 + 4 * 690 = 5160.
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
    for var j in 0 ..< 3 do
      Program.Bump(ref g);
      var k := lambda() => g.Length;
      r := r + await Program.Tick() + k();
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
