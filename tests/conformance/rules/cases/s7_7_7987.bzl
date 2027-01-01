//! case: s7_7_7987
//! doc: spec
//! section: 7.7
//! title: `??= y` without a marker moves a value of a move-only type into a local
//! rule: A `y` of a move-only type takes no marker there, as at `:=`
//! cites: 7.7, 15.3
//! expect: run
//! output: held 3
//!   disposed 3
//! issue: 11644
module Conf;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public choice Slot
  Empty,
  Has(owned It: Item);
end Slot;

public class Program
  public static method Main()
    var y := Slot.Has(new Item(3));
    var z: Slot? := null;
    z ??= y;
    case z of
      Has(var i) => Console.WriteLine($"held {i.N}"),
      _ => Console.WriteLine("empty")
    end;
  end Main;
end Program;
