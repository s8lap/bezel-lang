//! case: s39_3_7983
//! doc: spec
//! section: 39.3
//! title: a lambda body starts without the window of the body that disposed the field
//! rule: The body of a lambda starts without one, wherever the lambda is written or invoked
//! cites: 39.3, 37.1
//! expect: run
//! output: disposed 1
//!   False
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
    F!.Dispose();
    var f := lambda(): bool => F = null;
    return f();
  end Go;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    Console.WriteLine(h.Go(true));
  end Main;
end Program;
