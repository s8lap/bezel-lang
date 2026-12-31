//! case: s39_3_7986
//! doc: spec
//! section: 39.3
//! title: disposing and null-testing a query is no use of a variable that its closure captures
//! rule: Disposing the frame, its disposal at the end of the scope and a null test run no such closure, and are admitted
//! cites: 39.3, 27.5
//! expect: run
//! output: disposed 0
//!   False
//!   1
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
    Console.WriteLine(q is null);
    q.Dispose();
    Console.WriteLine(1);
  end Main;
end Program;
