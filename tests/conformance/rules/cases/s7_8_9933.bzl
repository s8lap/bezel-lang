//! case: s7_8_9933
//! doc: spec
//! section: 7.8
//! title: a bang-asserted mixed conditional is passed to a non-nullable function parameter
//! rule: `x!` asserts non-nullness. If `x` is null at runtime, `NullReferenceException` is raised. The result
//!   is the non-nullable form of the expression.
//! cites: 17.8, 28.9, 28.14
//! expect: run
//! stdout: 5400
//! notes: Harvested from the #9479 review (r43-rev-m200-9478, probe r09). Even i takes P (5), odd i takes g
//!   (35), and g!(1) = 7 follows: 100 x 12 + 100 x 42 = 5400.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Use(f: (int) -> int): int => f(5);
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var g: ((int) -> int)? := lambda(x: int) => x * 7;
      t := t + Program.Use((if i mod 2 = 0 then P else g)!) + g!(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
