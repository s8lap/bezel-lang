//! case: s39_4_7952
//! doc: spec
//! section: 39.4
//! title: a query on a fresh owning array may be bound to a name and holds the array
//! rule: The result holds what it took over, disposes it once, after its own cleanup, and
//!   carries the sources that it carries.
//! cites: 39.4, 37.6
//! expect: run
//! output: 1
//!   counted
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
    do
      using var q := Make().Where(lambda(i) => i.N > 1);
      Console.WriteLine(q.Count());
      Console.WriteLine("counted");
    end;
    Console.WriteLine("after");
  end Main;
end Program;
