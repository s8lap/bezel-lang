//! case: s41_1_6404
//! doc: spec
//! section: 41.1
//! title: a borrowing collection may not store an element read from a temporary collection
//! rule: A temporary is an admissible borrow source only within its boundary; a borrow or frame that
//!   would escape it is rejected, never lifetime-extended
//! cites: 36.4, 41.1
//! expect: reject
//! diagnostic: temporary
//! issue: 9434
module Conf;
import System.Collections.Generic;

public class Item
  public N: int := 7;
end Item;

public class Program
  static method LoadAll(): owned OwningArray<Item> => [new Item()];

  public static method Main()
    using var kept := new Array<Item>();
    kept.Add(LoadAll()[0]);
    Console.WriteLine(kept.Count);
  end Main;
end Program;
