//! case: s38_1_7950
//! doc: spec
//! section: 38.1
//! title: the marker in the expression body of a method with an owned return is rejected
//! rule: an expression body `=> move x` of a method, an operator or a lambda with such a return
//! cites: 38.1, 22.3
//! expect: reject
//! diagnostic: move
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
  static method Pass(owned x: Item): owned Item => move x;

  public static method Main()
    using var r := Pass(new Item(3));
    Console.WriteLine(r.N);
  end Main;
end Program;
