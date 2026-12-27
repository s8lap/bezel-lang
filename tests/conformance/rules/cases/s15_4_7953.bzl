//! case: s15_4_7953
//! doc: spec
//! section: 15.4
//! title: a fresh element in an owning literal that is a call argument is admitted
//! rule: or uses the owning family (`OwningArray<Connection>`), which takes ownership
//! cites: 15.4, 37.6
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

public class Program
  static method Total(xs: OwningArray<Item>): int => xs[0].N;

  public static method Main()
    Console.WriteLine(Total([new Item(6)]));
    Console.WriteLine("next");
  end Main;
end Program;
