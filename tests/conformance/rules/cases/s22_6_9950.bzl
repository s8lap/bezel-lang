//! case: s22_6_9950
//! doc: spec
//! section: 22.6
//! title: a literal makes a generic candidate exact after substitution, beating a converting method
//! rule: Surviving candidates enter the ranking below with their substituted signatures.
//! cites: 14.5
//! expect: run
//! output: first
//! issue: 10652
//! notes: With T = int the generic candidate is exact at both arguments. The compiler runs the
//!   non-generic one.
module Conf;
import System;
import System.Collections;
public class C
  public method F<T>(x: T, xs: Array<T>)
    Console.WriteLine("first");
  end F;
  public method F(x: int, xs: Array<double>)
    Console.WriteLine("second");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    c.F(1, [5, 6]);
    return 0;
  end Main;
end Program;
