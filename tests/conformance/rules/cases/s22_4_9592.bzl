//! case: s22_4_9592
//! doc: spec
//! section: 22.4
//! title: an inline out var captured in a loop left by break through an inner try/finally
//! rule: `out var name` declares a new variable inline.
//! cites: 22.4, 27.5, 28.9, 29.3
//! expect: run
//! stdout: 4560 3270
//! issue: 9763
//! notes: Harvested from the #9763 review (r43-rev-c209-9763, probe r_i_break_through_inner_finally). The expected
//!   output is the output of the same program with the inline `out var g` replaced by a declared `var g` (22.4:
//!   the inline form is one new variable in the enclosing block; 27.5: a modification of a captured variable is
//!   visible outside the lambda and vice versa). The base reads or writes the slot after it is released
//!   (heap-use-after-free). Hand trace: g starts as "s" + n, of length L = 2 + digits(n) - 1 (L is 2 for n in
//!   0..9, 3 for 10..99, 4 for 100..199); each k() appends one "x" and returns the new length. The loop runs j =
//!   0, 1, 2 and breaks on j = 2; each pass yields the new length and then its finally adds it. Yields: 0, L + 1,
//!   L + 2, L + 3, then L + 3: 4L + 9, total 4560 as in s22_4_9590; the finally adds (L + 1) + (L + 2) + (L + 3) =
//!   3L + 6: 10 * 12 + 90 * 15 + 100 * 18 = 3270.
module Conf;

public class Program
  public static acc: int := 0;
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;

  public static method Gen(n: int): IEnumerable<int>
    FreshS(out var g, n);
    yield return 0;
    for var j in 0 ..< 5 do
      try
        var k := lambda() => do g := g + "x"; return g.Length; end;
        yield return k();
        if j = 2 then
          break;
        end if;
      finally
        Program.acc := Program.acc + g.Length;
      end try;
    end for;
    yield return g.Length;
  end Gen;

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      try
        for var v in Gen(i) do sum := sum + v; end for;
      catch InvalidOperationException => sum := sum + 1000;
      end try;
    end for;
    Console.WriteLine($"{sum} {Program.acc}");
    return 0;
  end Main;
end Program;
