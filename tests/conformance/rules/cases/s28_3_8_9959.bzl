//! case: s28_3_8_9959
//! doc: spec
//! section: 28.3.8
//! title: a closure nested inside another lambda that is stored capture-free is admitted
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any
//!   collection, in a property or indexer, or through an `out` or `ref` parameter
//! cites: 28.3.8, 19.3, 35.5
//! expect: run
//! stdout: 19900
//! issue: 9710
//! notes: Harvested from the #9710 review (r43-rev-c181-9710, p10_nested_inside). The outer lambda is
//!   capture-free; the inner one captures b only inside the outer body and is invoked immediately,
//!   never stored. Sum of 0..199 is 19900.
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
  public static method Apply(f: (Slot) -> int, sl: Slot): int
    return f(sl);
  end Apply;
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      using var bx := new Box(i);
      total := total + Program.Apply(lambda(sl: Slot) => (case sl of Has(b, _, _) => (lambda() => b.v)(), Empty => 0), Slot.Has(bx, 1, "a"));
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
