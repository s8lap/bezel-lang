//! case: s39_4_7979
//! doc: spec
//! section: 39.4
//! title: leaving a loop early disposes the query and the array that it holds
//! rule: and both are disposed when the loop ends
//! cites: 39.4, 29.7
//! expect: run
//! output: 1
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
    for var x in Make().Where(lambda(i) => i.N > 0) do
      Console.WriteLine(x.N);
      break;
    end for;
    Console.WriteLine("after");
  end Main;
end Program;
