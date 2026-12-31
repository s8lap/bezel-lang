//! case: s15_4_7983
//! doc: spec
//! section: 15.4
//! title: a literal that is a constructor argument may borrow from a temporary
//! rule: and so is a call of a class's constructor with such an argument
//! cites: 15.4, 41.1
//! expect: run
//! output: disposed 3
//!   3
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

public class Reader(xs: Array<Item>)
  public N: int := xs[0].N;
end Reader;

public class Program
  public static method Main()
    using var h := new Reader([new Cell().F]);
    Console.WriteLine(h.N);
  end Main;
end Program;
