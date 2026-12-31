//! case: s39_2_7982
//! doc: spec
//! section: 39.2
//! title: a borrowing literal freezes none of its elements
//! rule: A heap collection is no such holder, whether the borrow came into it by a store or in a literal
//! cites: 39.2, 41.1
//! expect: run
//! output: disposed 1
//!   1
//!   1
//! issue: 11642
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
  static method Eat(owned x: Item): int => x.N;

  public static method Main()
    var x := new Item(1);
    using var xs: Array<Item> := [x];
    Console.WriteLine(Eat(move x));
    Console.WriteLine(xs.Count);
  end Main;
end Program;
