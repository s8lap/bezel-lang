//! case: s28_3_8_9953
//! doc: spec
//! section: 28.3.8
//! title: a closure over a case-arm binding passed to a plain function parameter is admitted
//! rule: it may be passed to a function-typed parameter, where the callee's use is bounded by its
//!   signature — call-bounded at a plain parameter
//! cites: 28.3.8, 19.3, 35.5
//! expect: run
//! stdout: 19900
//! issue: 9710
//! notes: Harvested from the #9710 review (r43-rev-c181-9710, p5_borrowed_arg). Call-bounded use of the
//!   callback; sum 0..199 is 19900.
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
  public static method Sum(sl: Slot): int
    var t := 0;
    case sl of
      Has(b, _, _) => t := Program.Apply(lambda() => b.v),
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
