//! case: s28_3_8_9958
//! doc: spec
//! section: 28.3.8
//! title: a closure over an int copy of the arm binding's field stored by a choice method is admitted
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any
//!   collection, in a property or indexer, or through an `out` or `ref` parameter
//! cites: 28.3.8, 19.3, 35.5
//! expect: run
//! stdout: 8
//! issue: 9710
//! notes: Harvested from the #9710 review (r43-rev-c181-9710, r0_issue_repro twin). Accepting twin of
//!   s28_3_8_9950: the closure captures an int copy, whose source set is empty, so the sink rule does
//!   not apply. 1 + 7 = 8.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public choice Slot Empty, Has(b: Box);
  public method RegN(xs: Array<() -> int>): int
    case this of
      Has(b) => do var v := b.v; xs.Add(lambda() => v); end,
      Empty => xs.Add(lambda() => 0)
    end case;
    return xs.Count;
  end RegN;
end Slot;

public class Program
  public static method Main()
    var fs := new Array<() -> int>();
    using var bx := new Box(7);
    var sl := Slot.Has(bx);
    var n := sl.RegN(fs);
    Console.WriteLine(n + fs[0]());
  end Main;
end Program;
