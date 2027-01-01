//! case: s7_7_7980
//! doc: spec
//! section: 7.7
//! title: `??=` stores an owned local into an `owned` field that is null
//! rule: At an `owned` field, an owning slot or a `set(owned)` accessor, the store transfers without a marker
//! cites: 7.7, 36.4, F.1
//! expect: run
//! output: 3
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

public class Keeper
  public owned Kept: Item? := null;
end Keeper;

public class Program
  public static method Main()
    using var k := new Keeper();
    var y := new Item(3);
    k.Kept ??= y;
    Console.WriteLine(k.Kept!.N);
  end Main;
end Program;
