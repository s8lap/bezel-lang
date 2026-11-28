//! case: s22_4_9596
//! doc: spec
//! section: 22.4
//! title: an inline out var captured in a case arm's loop and read after the case
//! rule: `out var name` declares a new variable inline.
//! cites: 22.4, 27.5, 28.9, 29.3
//! expect: run
//! stdout: 2116
//! issue: 9763
//! notes: Harvested from the #9763 review (r43-rev-c209-9763, probe s_i_case_arm_loop). The expected output is the
//!   output of the same program with the inline `out var g` replaced by a declared `var g` (22.4: the inline form
//!   is one new variable in the enclosing block; 27.5: a modification of a captured variable is visible outside
//!   the lambda and vice versa). The base reads or writes the slot after it is released (heap-use-after-free).
//!   Hand trace: g starts as "s" + n, of length L = 2 + digits(n) - 1 (L is 2 for n in 0..9, 3 for 10..99, 4 for
//!   100..199); each k() appends one "x" and returns the new length. When n mod 3 = 0 the arm loops and yields L +
//!   1, L + 2, L + 3 and the final yield is L + 3: 4L + 9; otherwise the arm appends one "q" (no yield) and the
//!   final yield is L + 1. Counts of n mod 3 = 0: 4 of 0..9, 30 of 10..99, 33 of 100..199. 4 * 17 + 6 * 3 + 30 *
//!   21 + 60 * 4 + 33 * 25 + 67 * 5 = 2116.
module Conf;

public class Program
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;

  public static method Gen(n: int): IEnumerable<int>
    FreshS(out var g, n);
    yield return 0;
    case n mod 3 of
      0 => do
        for var j in 0 ..< 3 do
          var k := lambda() => do g := g + "x"; return g.Length; end;
          yield return k();
        end for;
      end,
      _ => g := g + "q"
    end case;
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
