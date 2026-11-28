//! case: s27_5_9555
//! doc: spec
//! section: 27.5
//! title: an inline `out var` of a scalar record type captured by a lambda each pass is one
//!   variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 22.4, 28.9
//! expect: run
//! stdout: 140100
//! issue: 9737
//! notes: Harvested from the #9737 / #9732 review (r43-rev-c197-9737, probe
//!   s_p7_value_record_for). Hand trace: p is Pt(n, n+1); each of 3 passes adds 2n + 1, and
//!   the final read adds n + 1: 7n + 4 per call.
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
    FreshP(out var p, n);
    for var j in 0 ..< 3 do
      var k := lambda() => p.X + p.Y;
      r := r + k();
    end for;
    return r + p.Y;
  end Use;

  public static method Main()
    var sum := 0;
    for var i in 0 ..< 200 do
      sum := sum + Program.Use(i);
    end for;
    Console.WriteLine(sum);
  end Main;
end Program;
