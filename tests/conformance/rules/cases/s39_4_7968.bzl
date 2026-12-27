//! case: s39_4_7968
//! doc: spec
//! section: 39.4
//! title: the elements of a borrowing array keep their sources under a query
//! rule: The elements of a collection that borrows them keep the sources that they had.
//! cites: 39.4, 15.4, 41.1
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
    using var ys := new Array<Item>();
    ys.AddRange(xs.Sorted(lambda(l, r) => l.N - r.N).Where(lambda(i) => i.N > 0));
    Console.WriteLine(ys[0].N);
  end Main;
end Program;
