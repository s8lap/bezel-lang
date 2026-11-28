//! case: s22_4_9593
//! doc: spec
//! section: 22.4
//! title: an inline out var captured in an inner loop left by a labeled continue of the outer loop
//! rule: `out var name` declares a new variable inline.
//! cites: 22.4, 27.5, 28.9, 29.3
//! expect: run
//! stdout: 6250
//! issue: 9763
//! notes: Harvested from the #9763 review (r43-rev-c209-9763, probe r_i_labeled_outer_inner_capture). The expected
//!   output is the output of the same program with the inline `out var g` replaced by a declared `var g` (22.4:
//!   the inline form is one new variable in the enclosing block; 27.5: a modification of a captured variable is
//!   visible outside the lambda and vice versa). The base reads or writes the slot after it is released
//!   (heap-use-after-free). Hand trace: g starts as "s" + n, of length L = 2 + digits(n) - 1 (L is 2 for n in
//!   0..9, 3 for 10..99, 4 for 100..199); each k() appends one "x" and returns the new length. Each outer pass
//!   appends twice (j = 0, 1) and continues to the outer loop; the iterator yields 0, L + 1, L + 2, L + 3, L + 4
//!   and then L + 4: 5L + 14, so 10 * 24 + 90 * 29 + 100 * 34 = 6250.
module Conf;

public class Program
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;

  public static method Gen(n: int): IEnumerable<int>
    FreshS(out var g, n);
    yield return 0;
    outer: for var a in 0 ..< 2 do
      for var j in 0 ..< 3 do
        var k := lambda() => do g := g + "x"; return g.Length; end;
        yield return k();
        if j = 1 then
          continue outer;
        end if;
      end for;
    end outer;
    yield return g.Length;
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
