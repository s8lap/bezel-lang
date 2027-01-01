//! case: s39_3_7993
//! doc: spec
//! section: 39.3
//! title: a borrow that a test found null does not freeze the object it was read from
//! rule: No rule of this section rejects it, and the borrow freezes nothing
//! cites: 39.3, 39.2
//! expect: run
//! output: disposed 1
//!   True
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

public class Keeper
  public owned Kept: Item? := null;
end Keeper;

public class Program
  static method Take(owned k: Keeper)
    k.Kept := new Item(1);
  end Take;

  static method Go(): bool
    var k := new Keeper();
    var old := k.Kept;
    if old <> null then
      return false;
    end;
    Take(move k);
    return old = null;
  end Go;

  public static method Main()
    Console.WriteLine(Go());
  end Main;
end Program;
