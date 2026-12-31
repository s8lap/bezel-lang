//! case: s7_7_7985
//! doc: spec
//! section: 7.7
//! title: `??= y` without a marker is rejected at a local that owns its value
//! rule: `z ??= y;` is an error, since `y` without the marker is a borrow
//! cites: 7.7
//! expect: reject
//! diagnostic: borrow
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
    z ??= y;
    Console.WriteLine(z!.N);
  end Main;
end Program;
