//! case: s22_6_9953
//! doc: spec
//! section: 22.6
//! title: a parenthesized collection literal is graded as the literal
//! rule: The candidate is exact at the position when every element is exact at that type, and
//! cites: 22.6, 15.4
//! expect: run
//! output: int
//! issue: 10652
module Conf;

import System;
import System.Collections.Generic;

public class C
  public method F(xs: Array<double>)
    Console.WriteLine("double");
  end F;
  public method F(xs: Array<int>)
    Console.WriteLine("int");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    c.F(([5, 6]));
    return 0;
  end Main;
end Program;
