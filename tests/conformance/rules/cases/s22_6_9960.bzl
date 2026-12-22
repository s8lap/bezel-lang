//! case: s22_6_9960
//! doc: spec
//! section: 22.6
//! title: long constants are exact at Array<long> and converting at Array<double>
//! rule: The candidate is exact at the position when every element is exact at that type, and
//! cites: 22.6, 15.4
//! expect: run
//! output: long
//! issue: 10652
module Conf;

import System;
import System.Collections.Generic;

public class C
  public method F(xs: Array<double>)
    Console.WriteLine("double");
  end F;
  public method F(xs: Array<long>)
    Console.WriteLine("long");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    c.F([5L, 6L]);
    return 0;
  end Main;
end Program;
