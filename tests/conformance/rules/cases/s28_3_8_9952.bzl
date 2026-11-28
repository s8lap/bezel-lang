//! case: s28_3_8_9952
//! doc: spec
//! section: 28.3.8
//! title: a closure over a case-arm binding bound to a local and called is admitted
//! rule: it may be bound to a local, plain `var` or `using var` alike, whose scope does not strictly
//!   enclose any source's scope
//! cites: 28.3.8, 19.3, 35.5
//! expect: run
//! stdout: 19900
//! issue: 9710
//! notes: Harvested from the #9710 review (r43-rev-c181-9710, p1_local_called). Sum of 0..199 is 19900.
//!   The closure is bound to a local and called, never stored.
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
    var t := 0;
    case sl of
      Has(b, _, _) => do var f := lambda() => b.v; t := f(); end,
      Empty => t := 0
    end case;
    return t;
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
