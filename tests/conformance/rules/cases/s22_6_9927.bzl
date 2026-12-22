//! case: s22_6_9927
//! doc: spec
//! section: 22.6
//! title: a constructor call ranks a collection literal element that only one candidate can take
//! rule: every element expression is applicable at the target's element type, a key and a value each at its own
//! cites: 22.6, 15.4
//! expect: run
//! output: ints 1
module Conf;

import System;
import System.Collections.Generic;

public class K
  public constructor(ys: Array<Array<double>>)
    Console.WriteLine("doubles");
  end constructor;
  public constructor(xs: Array<IEnumerable<int>>)
    Console.WriteLine($"ints {xs.Count}");
  end constructor;
end K;
public class Program
  public static method Main(): int
    var a: Array<int> := [7, 8];
    using var k := new K([a]);
    return 0;
  end Main;
end Program;
