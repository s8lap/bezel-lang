//! case: s22_6_9946
//! doc: spec
//! section: 22.6
//! title: a nested literal is graded element by element: an empty inner one is exact at both
//! rule: The candidate is exact at the position when every element is exact at that type, and
//!   converting otherwise, each element graded as this section grades an argument, a nested
//!   literal by this paragraph.
//! cites: 15.4
//! expect: run
//! output: first
//! issue: 10652
//! notes: At Array<Array<int>> both inner literals are exact; at Array<Array<double>> the inner
//!   [1] converts, so the first candidate is exact and the second converting.
module Conf;
import System;
import System.Collections;
public class C
  public method F(xs: Array<Array<int>>)
    Console.WriteLine("first");
  end F;
  public method F(xs: Array<Array<double>>)
    Console.WriteLine("second");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    c.F([[], [1]]);
    return 0;
  end Main;
end Program;
