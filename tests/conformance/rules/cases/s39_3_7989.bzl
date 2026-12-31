//! case: s39_3_7989
//! doc: spec
//! section: 39.3
//! title: a frame that also borrows the disposed value itself is a holder of it
//! rule: A borrow of the variable's value that the frame holds besides
//! cites: 39.3, 27.5
//! expect: reject
//! diagnostic: disposed
//! issue: 11631
module Conf;

import System.Collections.Generic;
import System.Collections.Linq;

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
  static method Each(d: Item, f: () -> int): IEnumerable<int>
    yield return d.N + f();
  end Each;

  public static method Main()
    var d := new Item(1);
    using var q := Each(d, lambda() => d.N);
    d.Dispose();
    d := new Item(2);
    for var x in q do
      Console.WriteLine(x);
    end;
    d.Dispose();
  end Main;
end Program;
