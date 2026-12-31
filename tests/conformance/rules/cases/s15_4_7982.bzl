//! case: s15_4_7982
//! doc: spec
//! section: 15.4
//! title: a literal argument may borrow from a temporary where the call returns an owned object
//! rule: The admission does not depend on what the call returns
//! cites: 15.4, 41.1
//! expect: run
//! output: disposed 3
//!   1
//! issue: 11635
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
  public owned F: Item := new Item(3);
end Cell;

public class Program
  static method Copy(ys: Array<Item>): owned Array<Item> => [ys[0]];

  public static method Main()
    using var h := Copy([new Cell().F]);
    Console.WriteLine(h.Count);
  end Main;
end Program;
