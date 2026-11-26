//! case: s7_8_9932
//! doc: spec
//! section: 7.8
//! title: a conditional whose borrow arm is bang-asserted, then bang-asserted again, is passed to a call
//! rule: `x!` asserts non-nullness. If `x` is null at runtime, `NullReferenceException` is raised. The result
//!   is the non-nullable form of the expression.
//! cites: 17.8, 28.9, 28.14
//! expect: run
//! stdout: 11200
//! notes: Harvested from the #9479 review (r43-rev-m200-9478, probe r04). The merge is g! (35) and g!(3) = 21
//!   follows; 56 per pass; 200 x 56 = 11200.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Use(f: ((int) -> int)?): int
    if f <> null then return f!(5); end if;
    return 0;
  end Use;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var g: ((int) -> int)? := lambda(x: int) => x * 7;
      t := t + Program.Use((if i < 0 then P else g!)!) + g!(3);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
