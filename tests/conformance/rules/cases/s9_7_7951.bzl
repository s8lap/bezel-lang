//! case: s9_7_7951
//! doc: spec
//! section: 9.7
//! title: a record built from a borrow of a temporary is rejected
//! rule: or a borrow of one
//! cites: 9.7, 37.6
//! expect: reject
//! diagnostic: temporary
//! issue: 11614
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

public record Pair(A: Item, B: int);

public class Program
  public static method Main()
    var p := new Pair(new Cell().I, 5);
    Console.WriteLine(p.B);
  end Main;
end Program;
