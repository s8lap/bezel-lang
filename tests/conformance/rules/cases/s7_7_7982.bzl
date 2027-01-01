//! case: s7_7_7982
//! doc: spec
//! section: 7.7
//! title: an owned local may not be read after `??=` may have stored it in a field
//! rule: After `k.F ??= y;` the owned local `y` is consumed on one path and kept on the other, so it is maybe-consumed
//! cites: 7.7, 36.4
//! expect: reject
//! diagnostic: consumed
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
    Console.WriteLine(y.N);
  end Main;
end Program;
