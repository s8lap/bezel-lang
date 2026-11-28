//! case: s28_3_8_9955
//! doc: spec
//! section: 28.3.8
//! title: a stored closure capturing an int arm binding is admitted because the int carries no borrow
//! rule: a captured value that carries no borrow — a value type that holds none, a null-source value, a
//!   `string` — contributes nothing
//! cites: 28.3.8, 19.3, 35.5
//! expect: run
//! stdout: 20100
//! issue: 9710
//! notes: Harvested from the #9710 review (r43-rev-c181-9710, p2_int_payload). The int payload n = i + 1
//!   holds no borrow, so the stored closure's source set is empty. Sum of 1..200 is 20100.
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
      Has(_, n, _) => xs.Add(lambda() => n),
      Empty => xs.Add(lambda() => 0)
    end case;
  end Reg;
  public static method Main()
    var fs := new Array<() -> int>();
    var i := 0;
    var total := 0;
    while i < 200 do
      using var bx := new Box(i);
      Program.Reg(Slot.Has(bx, i + 1, "a"), fs);
      i := i + 1;
    end;
    for var f in fs do total := total + f(); end;
    Console.WriteLine(total);
  end Main;
end Program;
