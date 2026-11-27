//! case: s27_5_9952
//! doc: spec
//! section: 27.5
//! title: a conditional of two lambdas, one capturing the loop variable, passed as an argument, 200x
//! rule: A lambda captured inside the body sees that iteration's value.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 13900
//! issue: 9569
//! notes: Harvested from the #9569 review (r43-rev-c112-9569, probe p2_both_lambdas). A plain AOT
//!   run printed this output and aborted with a false over-release before the fix; the verdict is
//!   the output the lambda semantics give. Same arithmetic: 10400 from the even iterations and
//!   3500 from the odd ones.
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
      t := t + Program.Use((if i mod 2 = 0 then lambda(x: int) => x + i else lambda(x: int) => x * 7));
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
