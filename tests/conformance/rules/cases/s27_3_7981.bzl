//! case: s27_3_7981
//! doc: spec
//! section: 27.3
//! title: `=> move x` is rejected in a lambda whose inferred return is owned
//! rule: The return is the transfer, and `=> move x` is an error there as in a method
//! cites: 27.3, 38.1
//! expect: reject
//! diagnostic: move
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
  public static method Main()
    var f := lambda(owned x: Item) => move x;
    using var y := f(new Item(5));
    Console.WriteLine(y.N);
  end Main;
end Program;
