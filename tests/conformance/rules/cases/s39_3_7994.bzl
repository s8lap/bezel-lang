//! case: s39_3_7994
//! doc: spec
//! section: 39.3
//! title: a captured local with one live source may be read after the other was disposed
//! rule: Nor is a holder rejected where it has several sources and only some of them were disposed
//! cites: 39.3, 39.1
//! expect: run
//! output: disposed 1
//!   4
//!   disposed 4
//! issue: 11648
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

public record View(It: Item, K: int);

public class Program
  static method Go(y: Item): int
    var x := new Item(1);
    var v := new View(y, 0);
    var set := lambda() => do v := new View(x, 1); end;
    x.Dispose();
    return v.It.N;
  end Go;

  public static method Main()
    using var y := new Item(4);
    Console.WriteLine(Go(y));
  end Main;
end Program;
