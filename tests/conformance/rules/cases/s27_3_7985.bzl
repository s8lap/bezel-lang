//! case: s27_3_7985
//! doc: spec
//! section: 27.3
//! title: a `null` arm leaves the inferred owned return of a lambda as it is
//! rule: A `null` and a `throw` decide nothing
//! cites: 27.3
//! expect: run
//! output: 4
//!   disposed 4
//!   True
//! issue: 11640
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
    var f := lambda(some: bool) => (if some then new Item(4) else null);
    do
      using var y := f(true);
      Console.WriteLine(y?.N ?? -1);
    end;
    using var n := f(false);
    Console.WriteLine(n = null);
  end Main;
end Program;
