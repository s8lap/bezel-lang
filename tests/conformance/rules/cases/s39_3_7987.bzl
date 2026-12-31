//! case: s39_3_7987
//! doc: spec
//! section: 39.3
//! title: enumerating a query is a use of a disposed variable that its closure captures
//! rule: what can run the closure is a use of `d`: enumerating the frame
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
  public static method Main()
    using var xs: Array<int> := [1];
    var d := new Item(0);
    var q := xs.Where(lambda(a) => a > d.N);
    d.Dispose();
    for var a in q do
      Console.WriteLine(a);
    end;
  end Main;
end Program;
