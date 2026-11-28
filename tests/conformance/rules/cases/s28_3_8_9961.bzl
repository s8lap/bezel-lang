//! case: s28_3_8_9961
//! doc: spec
//! section: 28.3.8
//! title: an int computed from a case-arm closure and stored in an int collection is admitted
//! rule: it may be passed to a function-typed parameter, where the callee's use is bounded by its
//!   signature — call-bounded at a plain parameter
//! cites: 28.3.8, 19.3, 35.5
//! expect: run
//! stdout: 19900
//! issue: 9710
//! notes: Harvested from the #9710 review (r43-rev-c181-9710, p16_value_into_int_collection). What is
//!   stored is the int result of the call, not the function value, so the sink rule does not apply.
//!   Sum of 0..199 is 19900.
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
  public static method Apply(f: () -> int): int
    return f();
  end Apply;
  public static method Reg(sl: Slot, xs: Array<int>)
    case sl of
      Has(b, _, _) => xs.Add(Program.Apply(lambda() => b.v)),
      Empty => xs.Add(0)
    end case;
  end Reg;
  public static method Main()
    var ys := new Array<int>();
    var i := 0;
    var total := 0;
    while i < 200 do
      using var bx := new Box(i);
      Program.Reg(Slot.Has(bx, i, "a"), ys);
      i := i + 1;
    end;
    for var y in ys do total := total + y; end;
    Console.WriteLine(total);
  end Main;
end Program;
