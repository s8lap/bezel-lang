//! case: s39_3_7953
//! doc: spec
//! section: 39.3
//! title: a field that was disposed on one path is still not null
//! rule: The disposal does not empty the field, so the test would answer `false`.
//! cites: 39.3, 37.1
//! expect: run
//! output: disposed 1
//!   False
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
    if c then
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
