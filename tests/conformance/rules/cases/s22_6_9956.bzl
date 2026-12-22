//! case: s22_6_9956
//! doc: spec
//! section: 22.6
//! title: an exact Set<int> beats a converting Array<double>
//! rule: The candidate is exact at the position when every element is exact at that type, and
//! cites: 22.6, 15.4
//! expect: run
//! output: set
//! issue: 10652
module Conf;

import System;
import System.Collections.Generic;

public class C
  public method F(xs: Array<double>)
    Console.WriteLine("array");
  end F;
  public method F(xs: Set<int>)
    Console.WriteLine("set");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    c.F([5]);
    return 0;
  end Main;
end Program;
