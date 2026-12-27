//! case: s39_2_7950
//! doc: spec
//! section: 39.2
//! title: a value may not be moved into a call on itself
//! rule: `x.Eat(move x)` and `x.Child().Eat(move x)` are rejected at the `move`
//! cites: 39.2
//! expect: reject
//! diagnostic: borrow
//! issue: 11617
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
    var x := new Item(3);
    Console.WriteLine(x.Eat(move x));
  end Main;
end Program;
