//! case: s39_2_7981
//! doc: spec
//! section: 39.2
//! title: a closure that captures a local may not be called with that local moved
//! rule: A local closure that captures `x` carries `x`, so `f(move x)` is rejected
//! cites: 39.2, 39.1
//! expect: reject
//! diagnostic: borrow
//! issue: 11641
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
  public static method Main()
    var x := new Item(1);
    var f := lambda(owned j: Item): int => j.N + x.N;
    Console.WriteLine(f(move x));
  end Main;
end Program;
