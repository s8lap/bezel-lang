//! case: s27_5_9552
//! doc: spec
//! section: 27.5
//! title: an inline `out var` written by one lambda and read by another in every pass is one
//!   variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 22.4, 28.9
//! expect: run
//! stdout: 7830
//! issue: 9737
//! notes: Harvested from the #9737 / #9732 review (r43-rev-c197-9737, probe
//!   s_p5_two_lambdas_for). Hand trace with L = length of s{n}: pass j appends one x (length
//!   L + j + 1) and both lambdas read it, adding 2 * (L + j + 1); the passes add 6L + 12,
//!   and the final read adds L + 3: 7L + 15 per call.
module Conf;

public record Pt(X: int, Y: int);

public class Program
  public static method FreshS(out x: string, n: int)
    x := $"s{n}";
  end FreshS;

  public static method FreshP(out x: Pt, n: int)
    x := new Pt(n, n + 1);
  end FreshP;

  public static method Bump(ref x: string)
    x := x + "!";
  end Bump;

  public static method TryLt(out x: string, j: int, n: int): bool
    x := $"s{n + j}";
    return j < 3;
  end TryLt;

  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    for var j in 0 ..< 3 do
      var k1 := lambda() => do
        g := g + "x";
        return g.Length;
      end;
      var k2 := lambda() => g.Length;
      r := r + k1() + k2();
    end for;
    return r + g.Length;
  end Use;

  public static method Main()
    var sum := 0;
    for var i in 0 ..< 200 do
      sum := sum + Program.Use(i);
    end for;
    Console.WriteLine(sum);
  end Main;
end Program;
