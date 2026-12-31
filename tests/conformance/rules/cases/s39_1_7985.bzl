//! case: s39_1_7985
//! doc: spec
//! section: 39.1
//! title: a method reference gives its `ref` argument a borrow of the bound receiver
//! rule: Where a function value is invoked, the receiver is the function value, which contributes its source set
//! cites: 39.1, 39.2, 27.6
//! expect: reject
//! diagnostic: live
//! issue: 11649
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

public class Cell
  public owned F: Item := new Item(3);

  public method Put(ref r: Item)
    r := F;
  end Put;
end Cell;

public class Program
  static method Take(owned c: Cell): int => c.F.N;

  static method Go(y: Item): int
    var c := new Cell();
    var v := y;
    var put := c.Put;
    put(ref v);
    var n := Take(move c);
    return n + v.N;
  end Go;

  public static method Main()
    using var y := new Item(4);
    Console.WriteLine(Go(y));
  end Main;
end Program;
