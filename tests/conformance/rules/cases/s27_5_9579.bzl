//! case: s27_5_9579
//! doc: spec
//! section: 27.5
//! title: two lambdas on one iterator `out var` with a re-pass between them both read the new
//!   value
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 22.3, 22.4, 29.3, 30.1
//! expect: run
//! stdout: 5000
//! issue: 9742
//! notes: Harvested from the #9742 review (r43-rev-c197ff-9742, probe i_q7). The inline `out var`
//!   variable g is captured by a lambda inside a loop of a state-machine method; the lambda
//!   and the method must see one variable, so each read gives the latest value. L(n) is the
//!   length of "s" plus the digits of n; over n in 0..199 the L(n) add to 690. Hand trace:
//!   after each re-pass k1() and k2() both read a 5-character string: each yield is 10, two
//!   yields 20, the last yield 5: 25 per n; 200 * 25 = 5000.
module Conf;

public class Program
  public static method FreshS(out x: string, n: int)
    x := $"s{n}";
  end FreshS;

  public static method Bump(ref x: string)
    x := x + "!";
  end Bump;

  public static method Gen(n: int): IEnumerable<int>
    Program.FreshS(out var g, n);
    for var j in 0 ..< 2 do
      var k1 := lambda() => g.Length;
      Program.FreshS(out g, n + 1000 * (j + 1));
      var k2 := lambda() => g.Length;
      yield return k1() + k2();
    end for;
    yield return g.Length;
  end Gen;

  public static method Main()
    var sum := 0;
    for var i in 0 ..< 200 do
      for var v in Program.Gen(i) do
        sum := sum + v;
      end for;
    end for;
    Console.WriteLine(sum);
  end Main;
end Program;
