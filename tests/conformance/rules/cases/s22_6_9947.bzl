//! case: s22_6_9947
//! doc: spec
//! section: 22.6
//! title: an empty literal ranks a non-nullable collection parameter above the nullable one
//! rule: At a nullable parameter `C?` the literal is applicable where it is at `C`, and
//!   converting.
//! expect: run
//! output: second
//! issue: 10652
//! notes: An empty literal is exact at Array<int> and converting at Array<int>?.
module Conf;
import System;
import System.Collections;
public class C
  public method F(xs: Array<int>?)
    Console.WriteLine("first");
  end F;
  public method F(xs: Array<int>)
    Console.WriteLine("second");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    c.F([]);
    return 0;
  end Main;
end Program;
