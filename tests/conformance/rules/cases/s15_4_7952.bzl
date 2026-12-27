//! case: s15_4_7952
//! doc: spec
//! section: 15.4
//! title: an element that borrows from a temporary is rejected in a declared collection
//! rule: It is rejected where the collection outlives the statement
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

  public method Eat(owned o: Item): int => N + o.N;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public class Cell
  public owned I: Item := new Item(6);
end Cell;

public class Program
  public static method Main()
    var xs: Array<Item> := [new Cell().I];
    Console.WriteLine(xs.Count);
  end Main;
end Program;
