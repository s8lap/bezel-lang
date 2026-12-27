//! case: s41_1_7951
//! doc: spec
//! section: 41.1
//! title: a value may be replaced while a borrowing collection holds a borrow of it
//! rule: The holder may still be consumed or reassigned while the collection keeps the borrow
//! cites: 41.1, 39.5
//! expect: run
//! output: disposed 1
//!   1
//!   disposed 2
//! issue: 11623
module Conf;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  public method Eat(owned o: Item): int => N + o.N;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public class Program
  public static method Main()
    var a := new Item(1);
    using var xs := new Array<Item>();
    xs.Add(a);
    a := new Item(2);
    Console.WriteLine(xs.Count);
    a.Dispose();
  end Main;
end Program;
