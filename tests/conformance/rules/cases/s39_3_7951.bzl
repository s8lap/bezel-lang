//! case: s39_3_7951
//! doc: spec
//! section: 39.3
//! title: a `move` of a field after its explicit disposal is rejected
//! rule: a null test (`r.f = null`) and a `move` out of the field are rejected too
//! cites: 39.3, 38.4
//! expect: reject
//! diagnostic: disposed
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
    _ := move F;
    return c;
  end Go;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    Console.WriteLine(h.Go(true));
  end Main;
end Program;
