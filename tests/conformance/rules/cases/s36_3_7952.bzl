//! case: s36_3_7952
//! doc: spec
//! section: 36.3
//! title: an owned value may be assigned to a loop variable over an owning source
//! rule: and a loop variable over a source of type `IOwningEnumerable<T>` or its asynchronous
//!   form, such as `xs.Drain()`, are owned-state ones
//! cites: 36.3, 29.2, 38.3
//! expect: run
//! output: disposed 1
//!   9
//!   disposed 9
//! issue: 11618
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
    using var xs: OwningArray<Item> := [new Item(1)];
    for var x in xs.Drain() do
      x := new Item(9);
      using var y := move x;
      Console.WriteLine(y.N);
    end for;
  end Main;
end Program;
