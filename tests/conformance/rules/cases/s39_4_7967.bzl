//! case: s39_4_7967
//! doc: spec
//! section: 39.4
//! title: a copy of the elements of a query over a fresh owning array is rejected
//! rule: For a collection that owns its elements, and for an object of a user's class, the
//!   result is a source of each element
//! cites: 39.4, 41.1
//! expect: reject
//! diagnostic: temporary
//! issue: 11616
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

public class Program
  static method Make(): owned OwningArray<Item> => [new Item(1), new Item(2)];

  public static method Main()
    using var a := Make().Where(lambda(i) => i.N > 1).ToArray();
    Console.WriteLine(a.Count);
  end Main;
end Program;
