//! case: s31_2_7981
//! doc: spec
//! section: 31.2
//! title: an assignment after the `try` ends the old borrow on every path
//! rule: the ownership rules treat every statement of the protected block as a possible throw point for every arm and for the `finally`
//! cites: 31.2, 39.2, 7.4
//! expect: run
//! output: tried
//!   disposed 1
//!   9
//!   disposed 9
//! issue: 11633
module Conf;

import System.Collections.Generic;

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
  public static method Main()
    using var o := new Item(9);
    var items := new OwningArray<Item>();
    items.Add(new Item(1));
    var cur: Item? := null;
    for var x in items do cur := x; end;
    try
      Console.WriteLine("tried");
    catch var e: Exception =>
      Console.WriteLine("caught");
    end try;
    cur := o;
    items := new OwningArray<Item>();
    Console.WriteLine(cur?.N ?? -1);
  end Main;
end Program;
