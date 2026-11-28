//! case: s28_3_8_9951
//! doc: spec
//! section: 28.3.8
//! title: the same store from a static method over a choice parameter is rejected
//! rule: the bound name is a borrow whose source is the scrutinee's source
//! cites: 19.3, 35.5, 28.3.8
//! expect: reject
//! diagnostic: any collection
//! issue: 9710
//! notes: Harvested from the #9710 review (r43-rev-c181-9710, r0 variant). Static-method arm of the same
//!   rule; the scrutinee is a parameter.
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
      Has(b, _, _) => xs.Add(lambda() => b.v),
      Empty => xs.Add(lambda() => 0)
    end case;
  end Reg;
  public static method Main()
    var fs := new Array<() -> int>();
    using var bx := new Box(7);
    Program.Reg(Slot.Has(bx, 1, "a"), fs);
    Console.WriteLine(fs.Count);
  end Main;
end Program;
