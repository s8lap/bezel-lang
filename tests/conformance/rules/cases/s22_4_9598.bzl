//! case: s22_4_9598
//! doc: spec
//! section: 22.4
//! title: an inline out var captured in one async loop and written by a later loop that awaits
//! rule: `out var name` declares a new variable inline.
//! cites: 22.4, 27.5, 28.9, 30.1
//! expect: run
//! stdout: 8740
//! issue: 9763
//! notes: Harvested from the #9763 review (r43-rev-c209-9763, probe r_a_second_loop_writes). The expected output
//!   is the output of the same program with the inline `out var g` replaced by a declared `var g` (22.4: the
//!   inline form is one new variable in the enclosing block; 27.5: a modification of a captured variable is
//!   visible outside the lambda and vice versa). The base reads or writes the slot after it is released
//!   (heap-use-after-free). Hand trace: g starts as "s" + n, of length L = 2 + digits(n) - 1 (L is 2 for n in
//!   0..9, 3 for 10..99, 4 for 100..199); each k() appends one "x" and returns the new length. Tick() awaits to 1.
//!   The first loop adds (L + 1) + (L + 2) + (L + 3) = 3L + 6; the second loop appends "y" twice and adds (L + 4 +
//!   1) + (L + 5 + 1) = 2L + 11; the result adds g.Length = L + 5 and t = 1: 6L + 23. 10 * 35 + 90 * 41 + 100 * 47
//!   = 8740.
module Conf;

public class Program
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;

  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Use(n: int): Task<int>
    var r := 0;
    FreshS(out var g, n);
    var t := await Tick();
    for var j in 0 ..< 3 do
      var k := lambda() => do g := g + "x"; return g.Length; end;
      r := r + k();
    end for;
    for var j in 0 ..< 2 do
      g := g + "y";
      r := r + g.Length + await Tick();
    end for;
    return r + g.Length + t;
  end Use;

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      sum := sum + Program.Use(i).Result;
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
