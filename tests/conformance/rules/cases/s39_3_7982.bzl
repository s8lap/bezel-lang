//! case: s39_3_7982
//! doc: spec
//! section: 39.3
//! title: `??=` reads a disposed field and is rejected
//! rule: and so is `r.f ??= e;`, which reads the field first
//! cites: 39.3, 7.7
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
    F!.Dispose();
    F ??= new Item(4);
    return F!.N = 4;
  end Go;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    Console.WriteLine(h.Go(true));
  end Main;
end Program;
