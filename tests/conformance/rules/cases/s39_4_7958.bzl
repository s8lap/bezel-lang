//! case: s39_4_7958
//! doc: spec
//! section: 39.4
//! title: an enumerator of a temporary collection may not be bound to a name
//! rule: A call that is declared to return a collection type yields no such frame, and `using
//!   var e := Make().GetEnumerator();` is rejected.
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
    using var e := Make().GetEnumerator();
    while e.MoveNext() do
      Console.WriteLine(e.Current.N);
    end;
  end Main;
end Program;
