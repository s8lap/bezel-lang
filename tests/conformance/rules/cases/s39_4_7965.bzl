//! case: s39_4_7965
//! doc: spec
//! section: 39.4
//! title: a borrow of an element may not outlive the loop whose query holds the array
//! rule: For a collection that owns its elements, and for an object of a user's class, the
//!   result is a source of each element
//! cites: 39.4, 39.1
//! expect: reject
//! diagnostic: borrow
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
    using var first := new Item(9);
    var best := first;
    for var x in Make().Where(lambda(i) => i.N > 1) do
      best := x;
    end for;
    Console.WriteLine(best.N);
  end Main;
end Program;
