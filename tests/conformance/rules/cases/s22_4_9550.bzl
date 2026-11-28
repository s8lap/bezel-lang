//! case: s22_4_9550
//! doc: spec
//! section: 22.4
//! title: a `while` condition's inline `out var` captured by a body lambda keeps its last value
//!   after `break`
//! rule: The variable's scope is the enclosing block, from the call onward.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 2074
//! issue: 9732
//! notes: Harvested from the #9737 / #9732 review (r43-rev-c197-9737, probe
//!   s_p3b_row1_issue_repro). The variable is one variable of the enclosing block, in scope
//!   after the call and after the loop, so the lambda reads the current value. Hand trace:
//!   pass 0 sees s{n}, pass 1 sees s{n+1} and breaks, and the code after the loop reads
//!   s{n+1}: length(s{n}) + 2 * length(s{n+1}) per call, summed over n = 0..199.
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
    var j := 0;
    while TryLt(out var g, j, n) do
      var k := lambda() => g.Length;
      r := r + k();
      if j = 1 then break; end if;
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
