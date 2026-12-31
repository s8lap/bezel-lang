//! case: s39_3_7991
//! doc: spec
//! section: 39.3
//! title: a borrow has its sources again where the path that found it null meets another
//! rule: Where paths join, the borrow has the sources that it has on any of them
//! cites: 39.3, 7.4
//! expect: reject
//! diagnostic: write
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
    var seen := 0;
    if old <> null then
      seen := 1;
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
