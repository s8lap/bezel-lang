//! case: s28_3_8_9957
//! doc: spec
//! section: 28.3.8
//! title: a stored closure over a copy of the arm binding's field is admitted
//! rule: a captured value that carries no borrow — a value type that holds none, a null-source value, a
//!   `string` — contributes nothing
//! cites: 28.3.8, 19.3, 35.5
//! expect: run
//! stdout: 19900
//! issue: 9710
//! notes: Harvested from the #9710 review (r43-rev-c181-9710, p4_copy_local). The int copy v holds no
//!   borrow, so the stored closure's set is empty; this is the remedy the diagnostic of s28_3_8_9950
//!   suggests. Sum of 0..199 is 19900.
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
  public static method Reg(sl: Slot, xs: Array<() -> int>)
    case sl of
      Has(b, _, _) => do var v := b.v; xs.Add(lambda() => v); end,
      Empty => xs.Add(lambda() => 0)
    end case;
  end Reg;
  public static method Main()
    var fs := new Array<() -> int>();
    var i := 0;
    var total := 0;
    while i < 200 do
      using var bx := new Box(i);
      Program.Reg(Slot.Has(bx, i, "a"), fs);
      i := i + 1;
    end;
    for var f in fs do total := total + f(); end;
    Console.WriteLine(total);
  end Main;
end Program;
