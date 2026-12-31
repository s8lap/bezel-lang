//! case: s39_3_7984
//! doc: spec
//! section: 39.3
//! title: a plain assignment after `F?.Dispose()` gives the field a new value
//! rule: The other is a plain assignment `r.f := e;`
//! cites: 39.3, 38.3
//! expect: run
//! output: disposed 1
//!   True
//!   disposed 2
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
    F := new Item(2);
    return F!.N = 2;
  end Go;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    Console.WriteLine(h.Go(true));
  end Main;
end Program;
