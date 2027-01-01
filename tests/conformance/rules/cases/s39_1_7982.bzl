//! case: s39_1_7982
//! doc: spec
//! section: 39.1
//! title: a lambda may store a borrow of a captured local in its `ref` parameter
//! rule: in the body of a lambda, a borrow of a captured binding accordingly counts as sourced at the receiver
//! cites: 39.1
//! expect: run
//! output: 1
//!   disposed 1
//!   disposed 4
//! issue: 11649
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
    using var x := new Item(1);
    var v := new View(y, 0);
    var set := lambda(ref r: View) => do r := new View(x, 1); end;
    set(ref v);
    Console.WriteLine(v.It.N);
    return 0;
  end Go;

  public static method Main()
    using var y := new Item(4);
    Go(y);
  end Main;
end Program;
