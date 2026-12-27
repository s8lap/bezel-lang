//! case: s15_4_7951
//! doc: spec
//! section: 15.4
//! title: an element that borrows from a temporary is admitted in a literal argument
//! rule: It is admitted where the collection is itself a temporary of the same full expression
//! cites: 15.4, 41.1, 37.6
//! expect: run
//! output: 6
//!   disposed 6
//!   next
//! issue: 11620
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

public class Cell
  public owned I: Item := new Item(6);
end Cell;

public class Program
  static method Total(xs: Array<Item>): int => xs[0].N;

  public static method Main()
    Console.WriteLine(Total([new Cell().I]));
    Console.WriteLine("next");
  end Main;
end Program;
