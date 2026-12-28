//! case: s39_4_7985
//! doc: spec
//! section: 39.4
//! title: a query over a fresh owning array may not leave through an out parameter
//! rule: Every position that hands the result on is rejected: a `return`, a `yield return`, an
//!   `out` or `ref` location, a store into a field, a property, a collection, a slot of an
//!   owning inline array, a choice's payload or a captured variable, and a move into an `owned`
//!   parameter.
//! cites: 39.4, 22.3
//! expect: reject
//! diagnostic: query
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

  static method Fill(out owned q: IEnumerable<Item>)
    q := Make().Where(lambda(i) => i.N > 1);
  end Fill;

  public static method Main()
    Fill(out var q);
    Console.WriteLine(q.Count());
  end Main;
end Program;
