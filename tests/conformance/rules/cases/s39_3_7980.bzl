//! case: s39_3_7980
//! doc: spec
//! section: 39.3
//! title: a null test of a field after `F?.Dispose()` is rejected
//! rule: After `r.f?.Dispose()` the field is `null` or holds a disposed value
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
    F?.Dispose();
    return F = null;
  end Go;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    Console.WriteLine(h.Go(true));
  end Main;
end Program;
