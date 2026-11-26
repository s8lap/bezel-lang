//! case: s7_8_9934
//! doc: spec
//! section: 7.8
//! title: a bang-asserted conditional whose producer arm is a lambda capturing nothing is passed to a call
//! rule: `x!` asserts non-nullness. If `x` is null at runtime, `NullReferenceException` is raised. The result
//!   is the non-nullable form of the expression.
//! cites: 17.8, 28.9, 28.14
//! expect: run
//! stdout: 4100
//! notes: Harvested from the #9479 review (r43-rev-m200-9478, probe r06 narrowed to a non-capturing producer
//!   arm). Even i takes the lambda x + 1 (Use gives 6), odd i takes g (Use gives 35): 100 x 6 + 100 x 35
//!   = 4100. The capturing spelling of this probe aborts on the staging tree and is reported in the
//!   handback instead.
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
      t := t + Program.Use((if i mod 2 = 0 then lambda(x: int) => x + 1 else g)!);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
