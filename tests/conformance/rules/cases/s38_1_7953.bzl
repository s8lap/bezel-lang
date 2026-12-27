//! case: s38_1_7953
//! doc: spec
//! section: 38.1
//! title: an expression body may take the value out of a nullable owned field
//! rule: so `=> move _child;` at a nullable owned field is correct
//! cites: 38.1, 38.4
//! expect: run
//! output: 4
//!   disposed 4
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

public class Holder
  private owned _child: Item? := new Item(4);

  public method Take(): owned Item? => move _child;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    using var r := h.Take()!;
    Console.WriteLine(r.N);
  end Main;
end Program;
