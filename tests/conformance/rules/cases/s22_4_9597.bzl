//! case: s22_4_9597
//! doc: spec
//! section: 22.4
//! title: an inline out var captured in a loop inside an async try whose finally reads it after the loop
//! rule: `out var name` declares a new variable inline.
//! cites: 22.4, 27.5, 28.9, 30.1
//! expect: run
//! stdout: 134360
//! issue: 9763
//! notes: Harvested from the #9763 review (r43-rev-c209-9763, probe r_a_finally_around_loop). The expected output
//!   is the output of the same program with the inline `out var g` replaced by a declared `var g` (22.4: the
//!   inline form is one new variable in the enclosing block; 27.5: a modification of a captured variable is
//!   visible outside the lambda and vice versa). The base reads or writes the slot after it is released
//!   (heap-use-after-free). Hand trace: g starts as "s" + n, of length L = 2 + digits(n) - 1 (L is 2 for n in
//!   0..9, 3 for 10..99, 4 for 100..199); each k() appends one "x" and returns the new length. Tick() awaits to 1.
//!   Per n: r = (L + 2) + (L + 3) + (L + 4) = 3L + 9 after the loop, the finally adds 100 * (L + 3), and the
//!   result adds g.Length = L + 3 and t = 1: 104L + 313. 10 * 521 + 90 * 625 + 100 * 729 = 134360.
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
    try
      for var j in 0 ..< 3 do
        var k := lambda() => do g := g + "x"; return g.Length; end;
        r := r + k() + await Tick();
      end for;
    finally
      r := r + 100 * g.Length;
    end try;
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
