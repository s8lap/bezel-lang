//! case: s41_1_7982
//! doc: spec
//! section: 41.1
//! title: an element that a query gives may outlive the query
//! rule: so `var q := xs.Where(p).First();` is admitted
//! cites: 41.1, 29.11
//! expect: run
//! output: 1
//!   disposed 1
//! issue: 11638
module Conf;

import System.Collections.Generic;
import System.Collections.Linq;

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
    using var x := new Item(1);
    using var xs: Array<Item> := [x];
    var q := xs.Where(lambda(i) => i.N > 0).First();
    Console.WriteLine(q.N);
  end Main;
end Program;
