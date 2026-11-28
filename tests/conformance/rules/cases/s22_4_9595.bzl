//! case: s22_4_9595
//! doc: spec
//! section: 22.4
//! title: an inline out var of a record type, captured and rewritten by a lambda across two yields
//! rule: `out var name` declares a new variable inline.
//! cites: 22.4, 27.5, 29.3
//! expect: run
//! stdout: 279500
//! issue: 9763
//! notes: Harvested from the #9763 review (r43-rev-c209-9763, probe r_i_record_two_yields_before). The expected
//!   output is the output of the same program with the inline `out var g` replaced by a declared `var g` (22.4:
//!   the inline form is one new variable in the enclosing block; 27.5: a modification of a captured variable is
//!   visible outside the lambda and vice versa). The base reads or writes the slot after it is released
//!   (heap-use-after-free). Here g is a record value (a copy type) rewritten through the closure. Hand trace: g
//!   starts as Pt(n, n + 1); the iterator yields 0 and g.X = n, then k() rewrites g and returns n + 100, n + 200,
//!   n + 300, then yields g.X = n + 300: n + (3n + 600) + (n + 300) = 5n + 900. Over n = 0..199: 5 * 19900 + 900 *
//!   200 = 279500.
module Conf;

public record Pt(X: int, Y: int);

public class Program
  public static method FreshP(out x: Pt, n: int) x := new Pt(n, n + 1); end FreshP;

  public static method Gen(n: int): IEnumerable<int>
    FreshP(out var g, n);
    yield return 0;
    yield return g.X;
    for var j in 0 ..< 3 do
      var k := lambda() => do g := new Pt(g.X + 100, g.Y); return g.X; end;
      yield return k();
    end for;
    yield return g.X;
  end Gen;

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      for var v in Gen(i) do sum := sum + v; end for;
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
