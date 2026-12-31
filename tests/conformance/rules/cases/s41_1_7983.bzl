//! case: s41_1_7983
//! doc: spec
//! section: 41.1
//! title: an element of a collection that a call returns may be bound where no literal can own it
//! rule: for an element that an index or a terminal accessor (§29.11) reads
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
  static method Pick(xs: Array<Item>): owned Array<Item> => xs.ToArray();

  public static method Main()
    using var x := new Item(1);
    using var xs: Array<Item> := [x];
    var q := Pick(xs)[0];
    Console.WriteLine(q.N);
  end Main;
end Program;
