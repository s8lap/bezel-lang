//! case: s7_7_7981
//! doc: spec
//! section: 7.7
//! title: an owned local that `??=` does not store is disposed at the end of its scope
//! rule: at the end of its scope it is disposed only where it was not stored
//! cites: 7.7, 36.4
//! expect: run
//! output: disposed 4
//!   3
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
  static method Fill(k: Keeper)
    var y := new Item(4);
    k.Kept ??= y;
  end Fill;

  public static method Main()
    using var k := new Keeper();
    k.Kept := new Item(3);
    Fill(k);
    Console.WriteLine(k.Kept!.N);
  end Main;
end Program;
