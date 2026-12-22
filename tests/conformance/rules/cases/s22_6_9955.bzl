//! case: s22_6_9955
//! doc: spec
//! section: 22.6
//! title: an exact Array<int> beats a converting inline array of double
//! rule: The candidate is exact at the position when every element is exact at that type, and
//! cites: 22.6, 15.4
//! expect: run
//! output: array
//! issue: 10652
module Conf;

import System;
import System.Collections.Generic;

public class C
  public method F(xs: [2]double)
    Console.WriteLine("inline");
  end F;
  public method F(xs: Array<int>)
    Console.WriteLine("array");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    c.F([5, 6]);
    return 0;
  end Main;
end Program;
