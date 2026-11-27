//! case: s27_5_9950
//! doc: spec
//! section: 27.5
//! title: a conditional choosing a capturing lambda or a function local, forced non-null, as an argument
//! rule: A lambda captured inside the body sees that iteration's value.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 13900
//! issue: 9569
//! notes: Harvested from the #9569 review (r43-rev-c112-9569, probe p1_repro_bang). A plain AOT
//!   run printed this output and aborted with a false over-release before the fix; the verdict is
//!   the output the lambda semantics give. Even i calls x + i at 5, so 5 + i, summing to 100
//!   times 5 plus 9900 = 10400. Odd i calls g at 5 = 35, 100 times, 3500. Total 13900.
module Conf;

public class Program
  static method Use(f: ((int) -> int)?): int
    if f <> null then
      return f!(5);
    end if;
    return 0;
  end Use;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var g: ((int) -> int)? := lambda(x: int) => x * 7;
      t := t + Program.Use((if i mod 2 = 0 then lambda(x: int) => x + i else g)!);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
