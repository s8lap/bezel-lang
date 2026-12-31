//! case: s39_3_7988
//! doc: spec
//! section: 39.3
//! title: passing a query to a plain parameter is a use of a disposed variable that its closure captures
//! rule: and passing the frame where passing the closure would be a use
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
  static method Size(xs: IEnumerable<int>): int => xs.Count();

  public static method Main()
    using var xs: Array<int> := [1];
    var d := new Item(0);
    var q := xs.Where(lambda(a) => a > d.N);
    d.Dispose();
    Console.WriteLine(Size(q));
  end Main;
end Program;
