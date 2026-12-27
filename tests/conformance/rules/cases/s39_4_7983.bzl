//! case: s39_4_7983
//! doc: spec
//! section: 39.4
//! title: a loop over a query on a fresh object of a user's class runs
//! rule: take over an unbound owned temporary that is their receiver
//! cites: 39.4, 37.6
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

public class Shelf: IEnumerable<Item>
  private owned _items: OwningArray<Item> := [new Item(1), new Item(2)];

  public method GetEnumerator(): owned IEnumerator<Item> => _items.GetEnumerator();
end Shelf;

public class Program
  public static method Main()
    for var x in new Shelf().Where(lambda(i) => i.N > 1) do
      Console.WriteLine(x.N);
    end for;
    Console.WriteLine("after");
  end Main;
end Program;
