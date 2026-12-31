//! case: s27_3_7980
//! doc: spec
//! section: 27.3
//! title: a lambda without a target type infers an owned return from its owned parameter
//! rule: where every returned expression gives an owned value
//! cites: 27.3, 38.1
//! expect: run
//! output: 5
//!   disposed 5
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
    var f := lambda(owned x: Item) => x;
    using var y := f(new Item(5));
    Console.WriteLine(y.N);
  end Main;
end Program;
