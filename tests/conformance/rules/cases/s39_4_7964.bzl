//! case: s39_4_7964
//! doc: spec
//! section: 39.4
//! title: a borrow of an element stays valid while the query that holds the array lives
//! rule: A borrow of an element is checked against the result, as one that is read from a named
//!   collection is checked against the collection
//! cites: 39.4, 29.11
//! expect: run
//! output: 2
//!   disposed 2
//!   disposed 1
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
    using var q := Make().Where(lambda(i) => i.N > 1);
    var x := q.First();
    Console.WriteLine(x.N);
  end Main;
end Program;
