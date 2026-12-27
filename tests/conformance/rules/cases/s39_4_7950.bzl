//! case: s39_4_7950
//! doc: spec
//! section: 39.4
//! title: a loop over a query on a fresh owning array runs, and the array ends with the loop
//! rule: take over an unbound owned temporary that is their receiver
//! cites: 39.4, 37.6, 29.2
//! expect: run
//! output: 2
//!   disposed 2
//!   disposed 1
//!   after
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
    for var x in Make().Where(lambda(i) => i.N > 1) do
      Console.WriteLine(x.N);
    end for;
    Console.WriteLine("after");
  end Main;
end Program;
