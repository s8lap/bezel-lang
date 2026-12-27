//! case: s39_4_7958
//! doc: spec
//! section: 39.4
//! title: an enumerator of a fresh collection may be bound to a name and holds the collection
//! rule: The result holds what it took over, disposes it once, after its own cleanup, and
//!   carries the sources that it carries.
//! cites: 39.4, 29.1
//! expect: run
//! output: 1
//!   2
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
      using var e := Make().GetEnumerator();
      while e.MoveNext() do
        Console.WriteLine(e.Current.N);
      end;
    end;
    Console.WriteLine("after");
  end Main;
end Program;
