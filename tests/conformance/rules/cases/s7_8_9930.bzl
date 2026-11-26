//! case: s7_8_9930
//! doc: spec
//! section: 7.8
//! title: a bang-asserted mixed conditional is passed twice, to two parameters, and once more alone
//! rule: `x!` asserts non-nullness. If `x` is null at runtime, `NullReferenceException` is raised. The result
//!   is the non-nullable form of the expression.
//! cites: 17.8, 28.9, 28.14
//! expect: run
//! output: 15000
//! notes: Harvested from the #9479 review (r43-rev-m200-9478, probe r01). i < 0 is false, so the first merge
//!   is g (35); i >= 0 is true, so the second is P (5); the third merge is g (35): 75 per pass; 200 x 75
//!   = 15000.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Use(f: ((int) -> int)?): int
    if f <> null then return f!(5); end if;
    return 0;
  end Use;
  static method Two(a: ((int) -> int)?, b: ((int) -> int)?): int
    return Program.Use(a) + Program.Use(b);
  end Two;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var g: ((int) -> int)? := lambda(x: int) => x * 7;
      t := t + Program.Two((if i < 0 then P else g)!, (if i >= 0 then P else g)!) + Program.Use((if i < 0 then P else g)!);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
