//! case: s27_5_9577
//! doc: spec
//! section: 27.5
//! title: an `out var` re-passed in an outer iterator loop before an inner capture reads the
//!   latest value
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 22.3, 22.4, 29.3, 30.1
//! expect: run
//! stdout: 4380
//! issue: 9742
//! notes: Harvested from the #9742 review (r43-rev-c197ff-9742, probe i_q1). The inline `out var`
//!   variable g is captured by a lambda inside a loop of a state-machine method; the lambda
//!   and the method must see one variable, so each read gives the latest value. L(n) is the
//!   length of "s" plus the digits of n; over n in 0..199 the L(n) add to 690. Hand trace: j
//!   = 0 yields L(n) twice, j = 1 yields 5 twice, the last yield is 5: 2 L(n) + 15 per n; 2
//!   * 690 + 200 * 15 = 4380.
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
      Program.FreshS(out g, n + 1000 * j);
      for var q in 0 ..< 2 do
        var k := lambda() => g.Length;
        yield return k();
      end for;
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
