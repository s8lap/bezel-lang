//! case: s29_2_7981
//! doc: spec
//! section: 29.2
//! title: a literal source borrows the named objects that are its elements
//! rule: `for var x in [a, b] do` over two owned locals is admitted
//! cites: 29.2, 15.4
//! expect: run
//! output: 1
//!   2
//!   disposed 2
//!   disposed 1
//! issue: 11636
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

public class Program
  public static method Main()
    using var a := new Item(1);
    using var b := new Item(2);
    for var x in [a, b] do
      Console.WriteLine(x.N);
    end;
  end Main;
end Program;
