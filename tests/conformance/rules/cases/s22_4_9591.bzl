//! case: s22_4_9591
//! doc: spec
//! section: 22.4
//! title: an inline out var captured in a loop that throws, with the finally and catch outside the loop
//! rule: `out var name` declares a new variable inline.
//! cites: 22.4, 27.5, 28.9, 29.3, 31.2
//! expect: run
//! stdout: 201980 1090
//! issue: 9763
//! notes: Harvested from the #9763 review (r43-rev-c209-9763, probe r_i_throw_in_loop_finally_outside). The
//!   expected output is the output of the same program with the inline `out var g` replaced by a declared `var g`
//!   (22.4: the inline form is one new variable in the enclosing block; 27.5: a modification of a captured
//!   variable is visible outside the lambda and vice versa). The base reads or writes the slot after it is
//!   released (heap-use-after-free). Hand trace: g starts as "s" + n, of length L = 2 + digits(n) - 1 (L is 2 for
//!   n in 0..9, 3 for 10..99, 4 for 100..199); each k() appends one "x" and returns the new length. Per n the
//!   iterator yields 0, L + 1, L + 2 and throws after the second yield (j = 1): the finally adds L + 2 and the
//!   catch in Main adds 1000. Per n the sum is 2L + 1003: 10 * 1007 + 90 * 1009 + 100 * 1011 = 201980; the finally
//!   total is 10 * 4 + 90 * 5 + 100 * 6 = 1090.
module Conf;

public class Program
  public static acc: int := 0;
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;

  public static method Gen(n: int): IEnumerable<int>
    FreshS(out var g, n);
    yield return 0;
    try
      for var j in 0 ..< 3 do
        var k := lambda() => do g := g + "x"; return g.Length; end;
        yield return k();
        if j = 1 then
          throw new InvalidOperationException("t");
        end if;
      end for;
    finally
      Program.acc := Program.acc + g.Length;
    end try;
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
