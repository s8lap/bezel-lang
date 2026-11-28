//! case: s28_3_8_9563
//! doc: spec
//! section: 28.3.8
//! title: an owning-match arm storing a payload-capturing closure via nested `TryAdd` into a map
//!   is rejected
//! rule: a store of a function value admits a capture-free value and rejects one whose source set
//!   is non-empty
//! cites: 28.3.8, 28.11, 35.5
//! expect: reject
//! diagnostic: source set
//! issue: 9730
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   r11_nested_funcvalue_local). The closure captures the arm-scoped payload binding b, so
//!   its source set is non-empty, and TryAdd stores it at a collection slot of the outer
//!   dictionary d.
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
    var d := new Dictionary<int, () -> int>();
    var i := 0;
    var total := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var g := lambda() => b.v; var ok := d.TryAdd(i, g); if ok then total := total + 1; end; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
