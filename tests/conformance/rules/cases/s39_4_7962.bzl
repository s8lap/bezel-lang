//! case: s39_4_7962
//! doc: spec
//! section: 39.4
//! title: a query over a fresh owning array may not be returned
//! rule: may not leave the body while it holds, directly or through a query, an owning
//!   collection or an object of a user's class.
//! cites: 39.4, 37.6
//! expect: reject
//! diagnostic: query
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

  static method Kept(): IEnumerable<Item> => Make().Where(lambda(i) => i.N > 1);

  public static method Main()
    using var q := Kept();
    Console.WriteLine(q.Count());
  end Main;
end Program;
