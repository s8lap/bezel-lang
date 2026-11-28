//! case: s28_3_8_9564
//! doc: spec
//! section: 28.3.8
//! title: an owning-match arm storing a payload-capturing closure via `TryAdd` in a string hole
//!   is rejected
//! rule: a store of a function value admits a capture-free value and rejects one whose source set
//!   is non-empty
//! cites: 28.3.8, 28.11, 35.5
//! expect: reject
//! diagnostic: source set
//! issue: 9730
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   r12_writeline_nested_tryadd). The nested call sits inside an interpolated string; the
//!   store is still a store of a capture-bearing function value at a collection slot.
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
        Has(b) => do var s := $"{d.TryAdd(i, lambda() => b.v)}"; total := total + s.Length; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
