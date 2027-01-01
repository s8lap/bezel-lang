//! case: s39_3_7995
//! doc: spec
//! section: 39.3
//! title: a read through a captured local that holds the disposed source raises at run time
//! rule: it raises the exception if `v` then holds `x`
//! cites: 39.3, 37.1
//! expect: run
//! output: disposed 1
//!   stale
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
    set();
    x.Dispose();
    return v.It.N;
  end Go;

  public static method Main()
    using var y := new Item(4);
    try
      Console.WriteLine(Go(y));
    catch var e: DisposedAccessException =>
      Console.WriteLine("stale");
    end try;
  end Main;
end Program;
