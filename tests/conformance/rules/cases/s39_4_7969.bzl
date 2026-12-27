//! case: s39_4_7969
//! doc: spec
//! section: 39.4
//! title: a chain over a named array may be copied to an array
//! rule: The elements of a collection that borrows them keep the sources that they had.
//! cites: 39.4, 41.1
//! expect: run
//! output: 1
//!   disposed 1
//!   disposed 2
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
  public static method Main()
    using var a := new Item(2);
    using var b := new Item(1);
    using var xs: Array<Item> := [a, b];
    using var top := xs.Where(lambda(i) => i.N > 0).OrderBy(lambda(i) => i.N).ToArray();
    Console.WriteLine(top[0].N);
  end Main;
end Program;
