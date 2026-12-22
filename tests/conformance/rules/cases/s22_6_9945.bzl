//! case: s22_6_9945
//! doc: spec
//! section: 22.6
//! title: two integer constants are exact at Array<int> and converting at Array<double>
//! rule: So `F([5, 6])` against `F(xs: Array<double>)` beside `F(xs: Array<int>)` selects the
//!   second, where both constants are exact, and `F([1, 2.5])` reaches only the first.
//! expect: run
//! output: second
//!   first
//! issue: 10652
//! notes: The spec example itself. The compiler reports the first call as ambiguous.
module Conf;
import System;
import System.Collections;
public class C
  public method F(xs: Array<double>)
    Console.WriteLine("first");
  end F;
  public method F(xs: Array<int>)
    Console.WriteLine("second");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    c.F([5, 6]);
    c.F([1, 2.5]);
    return 0;
  end Main;
end Program;
