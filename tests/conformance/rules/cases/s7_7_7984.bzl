//! case: s7_7_7984
//! doc: spec
//! section: 7.7
//! title: `??= move y` into a local that owns its value transfers only where it stores
//! rule: Where `z` holds an owned value, `z ??= move y;` transfers
//! cites: 7.7
//! expect: run
//! output: 1
//!   disposed 1
//!   disposed 3
//! issue: 11644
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
    var y := new Item(3);
    var z: Item? := new Item(1);
    z ??= move y;
    Console.WriteLine(z!.N);
  end Main;
end Program;
