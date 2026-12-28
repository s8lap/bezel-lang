//! case: s39_4_7976
//! doc: spec
//! section: 39.4
//! title: a drain of a fresh owning array may not be looped over
//! rule: No other position takes a temporary over: not an argument (`xs.Concat(ys.Where(p))`),
//!   not the receiver of `Drain()` or of any other method that a program declares
//! cites: 39.4, 37.6
//! expect: reject
//! diagnostic: temporary
//! issue: 11616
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
  static method Make(): owned OwningArray<Item> => [new Item(1), new Item(2)];

  public static method Main()
    for var x in Make().Drain() do
      Console.WriteLine(x.N);
    end for;
  end Main;
end Program;
