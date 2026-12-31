//! case: s39_3_7981
//! doc: spec
//! section: 39.3
//! title: a read of a field that both arms of an `if` have disposed is rejected
//! rule: Each path may meet a disposal of its own, as after an `if` whose two arms both dispose the field
//! cites: 39.3, 37.1
//! expect: reject
//! diagnostic: disposed
//! issue: 11630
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

public class Holder
  public owned F: Item? := new Item(1);

  public method Go(c: bool): bool
    if c then
      F!.Dispose();
    else
      F!.Dispose();
    end;
    return F = null;
  end Go;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    Console.WriteLine(h.Go(true));
  end Main;
end Program;
