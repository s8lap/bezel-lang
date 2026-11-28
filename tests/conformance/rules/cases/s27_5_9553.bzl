//! case: s27_5_9553
//! doc: spec
//! section: 27.5
//! title: an inline `out var` re-passed as `out` each `while` pass before the lambda is formed is
//!   one variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 22.4, 28.9
//! expect: run
//! stdout: 4490
//! issue: 9737
//! notes: Harvested from the #9737 / #9732 review (r43-rev-c197-9737, probe
//!   s_p6_repass_out_before_capture_while). Hand trace: pass j rewrites g to s{n+1000j},
//!   then the lambda appends x and returns the length L(n+1000j) + 1; after the loop g is
//!   s{n+2000}x. The wrong fix this row catches is one that gives the lambda a cell the
//!   callee's `out` store does not reach.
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
    var j := 0;
    while j < 3 do
      FreshS(out g, n + 1000 * j);
      var k := lambda() => do
        g := g + "x";
        return g.Length;
      end;
      r := r + k();
      j := j + 1;
    end while;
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
