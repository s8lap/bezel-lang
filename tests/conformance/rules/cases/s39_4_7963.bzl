//! case: s39_4_7963
//! doc: spec
//! section: 39.4
//! title: a projection of a fresh owning array to numbers may be returned
//! rule: A result whose elements are of a class or interface type that is not runtime-managed
//! cites: 39.4, 37.6
//! expect: run
//! output: 10
//!   20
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

  static method Numbers(): IEnumerable<int> => Make().Select(lambda(i) => i.N * 10);

  public static method Main()
    for var n in Numbers() do
      Console.WriteLine(n);
    end for;
    Console.WriteLine("after");
  end Main;
end Program;
