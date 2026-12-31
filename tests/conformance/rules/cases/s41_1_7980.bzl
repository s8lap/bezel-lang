//! case: s41_1_7980
//! doc: spec
//! section: 41.1
//! title: an element read from a fresh copy may outlive the copy
//! rule: `var q := xs.ToArray()[0];` and `Show(new Pair(xs.ToArray()[0], 4))` are admitted
//! cites: 41.1, 36.4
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
    var q := xs.ToArray()[0];
    Console.WriteLine(q.N);
  end Main;
end Program;
