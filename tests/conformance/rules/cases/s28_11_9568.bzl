//! case: s28_11_9568
//! doc: spec
//! section: 28.11
//! title: an owning-match arm may store its payload borrow into an arm-local object's array
//!   through an alias
//! rule: stores the borrow; the element's source must outlive the collection's use of it
//! cites: 28.11, 35.5
//! expect: run
//! stdout: 200
//! issue: 9730
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   r13_alias_member_of_armlocal). Hold and its items array are created in the arm and die
//!   with it. Hand trace: each arm counts 1; 200 arms: 200.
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

public class Hold
  public owned items: Array<Box>;

  public constructor()
    items := new Array<Box>();
  end constructor;
end Hold;

public class Program
  public static method Main()
    var fs := new Array<() -> int>();
    var i := 0;
    var total := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do using var hold := new Hold(); var h := hold.items; h.Add(b); total := total + h.Count; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
