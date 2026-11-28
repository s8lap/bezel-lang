//! case: s28_3_8_9950
//! doc: spec
//! section: 28.3.8
//! title: a closure over a case-arm class binding stored in a collection by a choice method is rejected
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any
//!   collection, in a property or indexer, or through an `out` or `ref` parameter
//! cites: 28.3.8, 19.3, 35.5
//! expect: reject
//! diagnostic: any collection
//! issue: 9710
//! notes: Harvested from the #9710 review (r43-rev-c181-9710, r0_issue_repro). The arm binding b is a
//!   borrow whose source is the scrutinee's source (19.3), the closure captures it, so its source set
//!   is non-empty, and Add stores it in a collection. The accepting twin is s28_3_8_9958 (the closure
//!   captures a copy).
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
      Has(b) => xs.Add(lambda() => b.v),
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
    Console.WriteLine(sl.RegN(fs));
  end Main;
end Program;
