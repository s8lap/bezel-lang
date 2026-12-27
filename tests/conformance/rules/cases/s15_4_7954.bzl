//! case: s15_4_7954
//! doc: spec
//! section: 15.4
//! title: a literal that holds a borrow of a temporary may not be an owned argument
//! rule: as an `owned` argument, and in an owned field or slot
//! cites: 15.4, 41.1
//! expect: reject
//! diagnostic: temporary
//! issue: 11620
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

public class Cell
  public owned I: Item := new Item(6);
end Cell;

public class Program
  static method Keep(owned xs: Array<Item>): int => xs[0].N;

  public static method Main()
    Console.WriteLine(Keep([new Cell().I]));
  end Main;
end Program;
