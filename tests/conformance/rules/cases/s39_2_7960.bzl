//! case: s39_2_7960
//! doc: spec
//! section: 39.2
//! title: a move-only receiver may not be consumed by an argument of the same call
//! rule: `c.Eat(move c)` on an owning choice is rejected
//! cites: 39.2, 9.4, 35.4
//! expect: reject
//! diagnostic: borrow
//! issue: 11617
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
  Full(owned V: Item),
  Empty;

  public method Eat(owned o: Slot): int => 1;
end Slot;

public class Program
  public static method Main()
    var c := Slot.Full(new Item(3));
    Console.WriteLine(c.Eat(move c));
  end Main;
end Program;
