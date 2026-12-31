//! case: s39_3_7992
//! doc: spec
//! section: 39.3
//! title: a borrow that was found null and assigned again is a borrow of the new value
//! rule: it lasts until the local is assigned again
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
    if old <> null then
      return false;
    end;
    _item := new Item(2);
    old := _item;
    _item := new Item(3);
    return old = null;
  end Fill;
end Cache;

public class Program
  public static method Main()
    using var c := new Cache();
    Console.WriteLine(c.Fill());
  end Main;
end Program;
