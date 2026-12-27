//! case: s39_3_7952
//! doc: spec
//! section: 39.3
//! title: a field that is assigned `null` after its disposal may be tested
//! rule: Assign `r.f := null;` to empty it.
//! cites: 39.3, 38.3
//! expect: run
//! output: disposed 1
//!   True
//! issue: 11622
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

public class Holder
  public owned F: Item? := new Item(1);

  public method Go(c: bool): bool
    F!.Dispose();
    F := null;
    return F = null;
  end Go;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    Console.WriteLine(h.Go(true));
  end Main;
end Program;
