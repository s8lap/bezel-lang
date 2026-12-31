//! case: s27_3_7984
//! doc: spec
//! section: 27.3
//! title: a lambda that returns a captured binding infers a return that is not owned
//! rule: It is not `owned` where every returned expression is a borrow, a captured binding included
//! cites: 27.3, 36.2
//! expect: reject
//! diagnostic: owned
//! issue: 11640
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
    using var b := new Item(1);
    var f := lambda() => b;
    Console.WriteLine(Eat(f()));
  end Main;
end Program;
