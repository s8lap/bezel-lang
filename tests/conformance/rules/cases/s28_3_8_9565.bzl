//! case: s28_3_8_9565
//! doc: spec
//! section: 28.3.8
//! title: an owning-match arm storing its payload borrow via a conditional alias of an outer
//!   array is rejected
//! rule: stores the borrow; the element's source must outlive the collection's use of it
//! cites: 28.11, 35.5
//! expect: reject
//! diagnostic: outlive
//! issue: 9730
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   r14_alias_cond_mixed). h may name the outer array bs, which outlives the arm; the
//!   element's source b must outlive the collection's use of it, so the store is rejected
//!   whichever branch is taken.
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
        Has(b) => do var gs := new Array<Box>(); var h := (if i > 1000 then bs else gs); h.Add(b); total := total + h.Count; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
