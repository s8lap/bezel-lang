//! case: s39_4_7966
//! doc: spec
//! section: 39.4
//! title: an element of a query on a fresh owning array may not be bound past the expression
//! rule: A borrow of an element is checked against the result, as one that is read from a named
//!   collection is checked against the collection
//! cites: 39.4, 37.6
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
    var x := Make().Where(lambda(i) => i.N > 1).First();
    Console.WriteLine(x.N);
  end Main;
end Program;
