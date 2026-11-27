//! case: s27_5_9953
//! doc: spec
//! section: 27.5
//! title: a nested loop whose body passes a conditional expression capturing both loop variables
//! rule: A lambda captured inside the body sees that iteration's value.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1936
//! issue: 9569
//! notes: Harvested from the #9569 review (r43-rev-c112-9569, probe p3_nested). A plain AOT run
//!   printed this output and aborted with a false over-release before the fix; the verdict is the
//!   output the lambda semantics give. Every pair contributes 5; pairs with (i + j) mod 3 = 0 add
//!   i + j. 200 pairs give 1000, the multiples of 3 add 936, total 1936.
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
    for var j in 0 ..< 20 do
      for var i in 0 ..< 10 do
        t := t + Program.Use((if (i + j) mod 3 = 0 then lambda(x: int) => x + i + j else lambda(x: int) => x));
      end for;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
