//! case: s41_1_8005
//! doc: spec
//! section: 41.1
//! title: the keys of a fresh dictionary may be kept where the key class has a destructor
//! rule: What a copy takes from a borrowing-family temporary otherwise is sourced where its
//!   elements came from.
//! cites: 41.1, 15.4
//! expect: run
//! output: 4
//!   disposed 4
//! issue: 11624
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
  static method Index(k: Item): owned Dictionary<Item, Array<int>> => [k: [1, 2]];

  public static method Main()
    using var k := new Item(4);
    using var a := Index(k).Keys.ToArray();
    Console.WriteLine(a[0].N);
  end Main;
end Program;
