//! case: s39_2_7994
//! doc: spec
//! section: 39.2
//! title: an assignment to a local that no lambda captures ends the borrow that it held
//! rule: a read after the assignment is no use of the old borrow
//! cites: 39.2
//! expect: run
//! output: disposed 1
//!   5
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
    var n := Eat(move x);
    v := new View(y, 2);
    return n + v.It.N;
  end Go;

  public static method Main()
    using var y := new Item(4);
    Console.WriteLine(Go(y));
  end Main;
end Program;
