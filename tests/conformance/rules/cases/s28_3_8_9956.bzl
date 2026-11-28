//! case: s28_3_8_9956
//! doc: spec
//! section: 28.3.8
//! title: a stored closure capturing a string arm binding is admitted because a string carries no borrow
//! rule: a captured value that carries no borrow — a value type that holds none, a null-source value, a
//!   `string` — contributes nothing
//! cites: 28.3.8, 19.3, 35.5
//! expect: run
//! stdout: 400
//! issue: 9710
//! notes: Harvested from the #9710 review (r43-rev-c181-9710, p3_string_payload). A string is
//!   runtime-managed and contributes nothing (clause 1). 200 closures, each returning "ab", total
//!   length 400.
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
  public static method Reg(sl: Slot, xs: Array<() -> string>)
    case sl of
      Has(_, _, s) => xs.Add(lambda() => s),
      Empty => xs.Add(lambda() => "")
    end case;
  end Reg;
  public static method Main()
    var fs := new Array<() -> string>();
    var i := 0;
    var total := 0;
    while i < 200 do
      using var bx := new Box(i);
      Program.Reg(Slot.Has(bx, i, "ab"), fs);
      i := i + 1;
    end;
    for var f in fs do total := total + f().Length; end;
    Console.WriteLine(total);
  end Main;
end Program;
