//! case: s22_6_9948
//! doc: spec
//! section: 22.6
//! title: a const byte element is exact at Array<byte> and converting at Array<int>
//! rule: The candidate is exact at the position when every element is exact at that type, and
//!   converting otherwise, each element graded as this section grades an argument, a nested
//!   literal by this paragraph.
//! cites: 17.14
//! expect: run
//! output: first
//! issue: 10652
//! notes: A const is read at its declared type, byte, as an argument and as an element.
module Conf;
import System;
import System.Collections;
public class C
  public method F(xs: Array<byte>)
    Console.WriteLine("first");
  end F;
  public method F(xs: Array<int>)
    Console.WriteLine("second");
  end F;
end C;
public class Program
  private const N: byte := 5;
  public static method Main(): int
    using var c := new C();
    c.F([N]);
    return 0;
  end Main;
end Program;
