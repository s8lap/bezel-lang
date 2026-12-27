//! case: s39_2_7951
//! doc: spec
//! section: 39.2
//! title: a value may not be moved into a call on something borrowed from it
//! rule: `x.Eat(move x)` and `x.Child().Eat(move x)` are rejected at the `move`
//! cites: 39.2, 26.1
//! expect: reject
//! diagnostic: borrow
//! issue: 11617
module Conf;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  public method Eat(owned o: Item): int => N + o.N;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public class Tray
  private owned _i: Item := new Item(1);

  public method Child(): Item => _i;
end Tray;

public class Bin
  public static method Drop(owned t: Tray): int => 1;
end Bin;

public extension Item
  public method Take(owned t: Tray): int => this.N;
end extension;

public class Program
  public static method Main()
    var x := new Tray();
    Console.WriteLine(x.Child().Take(move x));
  end Main;
end Program;
