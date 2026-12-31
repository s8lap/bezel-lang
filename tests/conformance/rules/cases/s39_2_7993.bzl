//! case: s39_2_7993
//! doc: spec
//! section: 39.2
//! title: a second local for the new value lifts the freeze of a captured local
//! rule: The remedy is a second local for the new value
//! cites: 39.2
//! expect: run
//! output: disposed 1
//!   6
//!   disposed 4
//! issue: 11647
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
  static method Eat(owned x: Item): int
    return x.N;
  end Eat;

  static method Go(y: Item): int
    var x := new Item(1);
    var v := new View(x, 1);
    var show := lambda(): int => v.It.N;
    var n := show() + Eat(move x);
    var w := new View(y, 2);
    return n + w.It.N;
  end Go;

  public static method Main()
    using var y := new Item(4);
    Console.WriteLine(Go(y));
  end Main;
end Program;
