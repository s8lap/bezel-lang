//! case: s22_6_9933
//! doc: spec
//! section: 22.6
//! title: dictionary literals exact in the key at one candidate and in the value at the other are ambiguous
//! rule: all rely on implicit conversions that this rule treats as equally ranked
//! cites: 22.6, 15.4
//! expect: reject
//! diagnostic: ambiguous
module Conf;

import System;
import System.Collections.Generic;

public class C
  public method F(xs: Dictionary<long, int>)
    Console.WriteLine("key long");
  end F;
  public method F(xs: Dictionary<int, long>)
    Console.WriteLine("value long");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    c.F([1: 2]);
    return 0;
  end Main;
end Program;
