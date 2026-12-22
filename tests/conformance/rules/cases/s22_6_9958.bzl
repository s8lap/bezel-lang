//! case: s22_6_9958
//! doc: spec
//! section: 22.6
//! title: a narrowed nullable element is exact at the non-null element type
//! rule: The candidate is exact at the position when every element is exact at that type, and
//! cites: 22.6, 15.4
//! expect: run
//! output: int
//! issue: 10652
module Conf;

import System;
import System.Collections.Generic;

public class C
  public method F(xs: Array<int?>)
    Console.WriteLine("nullable");
  end F;
  public method F(xs: Array<int>)
    Console.WriteLine("int");
  end F;
  public static method G(): int? => 4;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    var n: int? := C.G();
    if n = null then return 1; end;
    c.F([n]);
    return 0;
  end Main;
end Program;
