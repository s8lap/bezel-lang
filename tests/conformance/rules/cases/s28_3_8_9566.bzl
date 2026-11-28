//! case: s28_3_8_9566
//! doc: spec
//! section: 28.3.8
//! title: an owning-match arm storing its payload borrow through an alias of an outer collection
//!   is rejected
//! rule: stores the borrow; the element's source must outlive the collection's use of it
//! cites: 28.11, 35.5
//! expect: reject
//! diagnostic: outlive
//! issue: 9730
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   r15_alias_borrow_outer). h is an alias of the outer array bs, so the stored borrow of b
//!   outlives the arm that owns b.
module Conf;

public class Inner
  public n: int;

  public constructor(x: int)
    n := x;
  end constructor;
end Inner;



public class Box
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public choice OSlot Empty, Has(owned b: Box);
end OSlot;

public class Program
  public static method Main()
    var fs := new Array<() -> int>();
    var bs := new Array<Box>();
    var i := 0;
    var total := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var h := bs; h.Add(b); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
