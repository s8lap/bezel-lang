//! case: s7_8_9931
//! doc: spec
//! section: 7.8
//! title: the same bang-asserted mixed conditional passed twice in one call leaves the nullable local callable
//! rule: `x!` asserts non-nullness. If `x` is null at runtime, `NullReferenceException` is raised. The result
//!   is the non-nullable form of the expression.
//! cites: 17.8, 28.9, 28.14
//! expect: run
//! output: 15400
//! notes: Harvested from the #9479 review (r43-rev-m200-9478, probe r02). Both merges are g: 35 + 35 = 70,
//!   then g!(1) = 7; 77 per pass; 200 x 77 = 15400. g must survive both calls.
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
      t := t + Program.Two((if i < 0 then P else g)!, (if i < 0 then P else g)!) + g!(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
