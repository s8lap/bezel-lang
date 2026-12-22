//! case: s22_6_9959
//! doc: spec
//! section: 22.6
//! title: a nested literal is not applicable to a parameter whose element type is int
//! rule: every element expression is applicable at the target's element type, a key and a value each at its own
//! cites: 22.6, 15.4
//! expect: run
//! output: nested
//! issue: 10652
module Conf;

import System;
import System.Collections.Generic;

public class C
  public method F(xs: Array<int>)
    Console.WriteLine("flat");
  end F;
  public method F(xs: Array<Array<int>>)
    Console.WriteLine("nested");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    c.F([[1], [2, 3]]);
    return 0;
  end Main;
end Program;
