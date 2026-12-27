//! case: s39_4_7953
//! doc: spec
//! section: 39.4
//! title: a query on a temporary receiver that is consumed in the same expression runs
//! rule: is admissible only when the returned frame is itself fully consumed within the same
//!   full expression
//! cites: 39.4, 37.6, 41.1
//! expect: run
//! output: 1
//!   disposed 2
//!   disposed 1
//!   after
//! issue: 11616
module Conf;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  public method Eat(owned o: Item): int => N + o.N;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public class Program
  static method Make(): owned OwningArray<Item> => [new Item(1), new Item(2)];

  public static method Main()
    Console.WriteLine(Make().Where(lambda(i) => i.N > 1).Count());
    Console.WriteLine("after");
  end Main;
end Program;
