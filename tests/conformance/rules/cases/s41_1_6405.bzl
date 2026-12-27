//! case: s41_1_6405
//! doc: spec
//! section: 41.1
//! title: the elements, a copy and a query of a named owning collection may all be kept beside it
//! rule: A copy of a fresh temporary's element borrows is rejected wherever it lands
//! cites: 39.4, 41.1
//! expect: run
//! output: 3
//!   2
//!   1
//! issue: 9434
module Conf;
import System.Collections.Generic;
import System.Collections.Linq;

public class Item
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Item;

public class Program
  static method LoadAll(): owned OwningArray<Item> => [new Item(1), new Item(2)];

  public static method Main()
    using var all := LoadAll();
    using var kept := new Array<Item>();
    kept.Add(all[0]);
    kept.AddRange(all);
    Console.WriteLine(kept.Count);
    using var copy := all.ToArray();
    Console.WriteLine(copy.Count);
    using var large := all.Where(lambda(x: Item) => x.N > 1);
    Console.WriteLine(large.Count());
  end Main;
end Program;
