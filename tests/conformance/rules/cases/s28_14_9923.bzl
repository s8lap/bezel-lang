//! case: s28_14_9923
//! doc: spec
//! section: 28.14
//! title: one value for two call-bounded parameters of a callee that merges each with a method reference
//! rule: Within the callee the callback may be invoked, bound to locals, and passed on as an argument to
//!   another call-bounded parameter
//! cites: 28.9, 28.3
//! expect: run
//! stdout: 5600
//! notes: Harvested from the #9478 review (r43-rev-m200-9478, probe p05). Two takes g for a and b: f(1) + h(2)
//!   = 7 + 14 = 21, plus g(1) = 7, so 28 per call; 200 x 28 = 5600.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method Two(a: (int) -> int, b: (int) -> int, c: bool): int
    var f := (if c then P else a);
    var h := (if c then Q else b);
    return f(1) + h(2);
  end Two;
  static method Run(g: (int) -> int, i: int): int
    return Program.Two(g, g, i < 0) + g(1);
  end Run;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var g := lambda(x: int) => x * 7;
      t := t + Program.Run(g, i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
