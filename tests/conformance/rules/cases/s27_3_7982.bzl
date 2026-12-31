//! case: s27_3_7982
//! doc: spec
//! section: 27.3
//! title: the return-type ascription of a lambda may say `owned`
//! rule: It may say `owned`, under the rules for a method's return type
//! cites: 27.3, 36.2, A.7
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
    var f := lambda(owned x: Item): owned Item => x;
    using var y := f(new Item(5));
    Console.WriteLine(y.N);
  end Main;
end Program;
