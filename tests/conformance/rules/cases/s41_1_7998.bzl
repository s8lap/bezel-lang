//! case: s41_1_7998
//! doc: spec
//! section: 41.1
//! title: a copy of a fresh array over a class with a destructor is admitted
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
  static method Pass(w: Item): owned Array<Item>
    var r: Array<Item> := [];
    r.Add(w);
    return r;
  end Pass;

  public static method Main()
    using var w := new Item(4);
    using var a := Pass(w).ToArray();
    Console.WriteLine(a[0].N);
  end Main;
end Program;
