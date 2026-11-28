//! case: s28_11_9569
//! doc: spec
//! section: 28.11
//! title: an owning-match arm may pass a payload-capturing closure to a call that stores only its
//!   int result
//! rule: stores the borrow; the element's source must outlive the collection's use of it
//! cites: 28.11, 35.5
//! expect: run
//! stdout: 20100
//! issue: 9730
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   r07_apply_nested_int). Apply runs the closure at once and returns an int; the closure
//!   itself is stored nowhere. Hand trace: ns holds i + 1 elements after arm i, so the total
//!   is 1 + 2 + ... + 200 = 20100.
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

public class Util
  public static method Apply(f: () -> int): int => f();
end Util;

public class Program
  public static method Main()
    var fs := new Array<() -> int>();
    var ns := new Array<int>();
    var i := 0;
    var total := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do ns.Add(Util.Apply(lambda() => b.v)); total := total + ns.Count; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
