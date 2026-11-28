//! case: s27_5_9574
//! doc: spec
//! section: 27.5
//! title: two lambdas on one async `out var` with a re-pass between them both read the new value
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 22.3, 22.4, 29.3, 30.1
//! expect: run
//! stdout: 5400
//! issue: 9742
//! notes: Harvested from the #9742 review (r43-rev-c197ff-9742, probe a_q7). The inline `out var`
//!   variable g is captured by a lambda inside a loop of a state-machine method; the lambda
//!   and the method must see one variable, so each read gives the latest value. L(n) is the
//!   length of "s" plus the digits of n; over n in 0..199 the L(n) add to 690. Hand trace:
//!   k1 shares g with the method (this section), so after the re-pass both k1() and k2()
//!   read "s" + (n + 1000 (j + 1)), 5 characters: each pass adds 1 + 5 + 5 = 11; two passes
//!   22; the return adds 5: 27 per n; 200 * 27 = 5400.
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
      var k1 := lambda() => g.Length;
      Program.FreshS(out g, n + 1000 * (j + 1));
      var k2 := lambda() => g.Length;
      r := r + await Program.Tick() + k1() + k2();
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
