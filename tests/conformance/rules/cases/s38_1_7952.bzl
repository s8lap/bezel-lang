//! case: s38_1_7952
//! doc: spec
//! section: 38.1
//! title: an expression body with an owned return transfers without a marker
//! rule: one spelling per site: the announcement is the spelling there
//! cites: 38.1
//! expect: run
//! output: 3
//!   disposed 3
//! issue: 11621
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
  static method Pass(owned x: Item): owned Item => x;

  public static method Main()
    using var r := Pass(new Item(3));
    Console.WriteLine(r.N);
  end Main;
end Program;
