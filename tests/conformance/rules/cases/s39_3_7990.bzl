//! case: s39_3_7990
//! doc: spec
//! section: 39.3
//! title: a borrow that a test found null may be used after its field was written
//! rule: No rule of this section rejects it, and the borrow freezes nothing
//! cites: 39.3, 7.4
//! expect: run
//! output: True
//!   disposed 2
//! issue: 11646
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

public class Cache
  private owned _item: Item? := null;

  public method Fill(): bool
    var old := _item;
    if old <> null then
      return false;
    end;
    _item := new Item(2);
    return old = null;
  end Fill;
end Cache;

public class Program
  public static method Main()
    using var c := new Cache();
    Console.WriteLine(c.Fill());
  end Main;
end Program;
