//! case: s27_5_9554
//! doc: spec
//! section: 27.5
//! title: an inline `out var` passed `ref` each `for` pass before the lambda is formed is one
//!   variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 22.4, 28.9
//! expect: run
//! stdout: 6360
//! issue: 9737
//! notes: Harvested from the #9737 / #9732 review (r43-rev-c197-9737, probe
//!   s_p8_ref_before_capture_for). Hand trace with L = length of s{n}: each pass appends !
//!   (Bump) then x, so pass j reads length L + 2(j + 1); the passes add 3L + 12 and the
//!   final read adds L + 6: 4L + 18 per call.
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
      Bump(ref g);
      var k := lambda() => do
        g := g + "x";
        return g.Length;
      end;
      r := r + k();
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
