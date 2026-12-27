//! case: s15_4_7950
//! doc: spec
//! section: 15.4
//! title: a fresh element in a borrowing literal that is a call argument is rejected
//! rule: is rejected at the literal site, wherever the literal stands, a call argument included
//! cites: 15.4, 37.3
//! expect: reject
//! diagnostic: fresh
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

public class Program
  static method Total(xs: Array<Item>): int => xs[0].N;

  public static method Main()
    Console.WriteLine(Total([new Item(6)]));
  end Main;
end Program;
