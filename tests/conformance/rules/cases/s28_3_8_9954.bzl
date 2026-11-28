//! case: s28_3_8_9954
//! doc: spec
//! section: 28.3.8
//! title: a case-expression yielding closures over an arm binding, bound to a local, is admitted
//! rule: it may be bound to a local, plain `var` or `using var` alike, whose scope does not strictly
//!   enclose any source's scope
//! cites: 28.3.8, 19.3, 35.5
//! expect: run
//! stdout: 19900
//! issue: 9710
//! notes: Harvested from the #9710 review (r43-rev-c181-9710, p9_caseexpr_local). The case expression's
//!   value is a function value bound to a local and called within the scrutinee's life; sum 0..199 is
//!   19900.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public choice Slot Empty, Has(b: Box, n: int, s: string);
end Slot;

public class Program
  public static method Sum(sl: Slot): int
    var f := (case sl of Has(b, _, _) => lambda() => b.v, Empty => lambda() => 0);
    return f();
  end Sum;
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      using var bx := new Box(i);
      total := total + Program.Sum(Slot.Has(bx, 1, "a"));
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
