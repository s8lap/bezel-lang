//! case: s38_1_7951
//! doc: spec
//! section: 38.1
//! title: the marker in the expression body of a lambda with an owned return is rejected
//! rule: an expression body `=> move x` of a method, an operator or a lambda with such a return
//! cites: 38.1, 27.3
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
  public static method Main()
    var f: (owned Item) -> owned Item := lambda(owned x) => move x;
    using var r := f(new Item(3));
    Console.WriteLine(r.N);
  end Main;
end Program;
