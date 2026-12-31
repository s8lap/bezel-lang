//! case: s7_7_7983
//! doc: spec
//! section: 7.7
//! title: a `move` marker on the right side of `??=` into an `owned` field is redundant
//! rule: `k.F ??= move y;` has a redundant marker and is an error, as `k.F := move y;` is
//! cites: 7.7, 36.4
//! expect: reject
//! diagnostic: redundant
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
    k.Kept ??= move y;
  end Main;
end Program;
