//! case: s12_2_9753
//! doc: spec
//! section: 12.2
//! title: a member named like an invisible private virtual is a distinct member
//! rule: When a base member was invisible at the derived declaration site, the derived
//!   declaration creates a distinct member
//! cites: 12.2, 12.1
//! expect: run
//! output: 1
//!   2
//! notes: rv-10839 probe s06.
module Conf;
import System;
public class A
  private virtual method F(): int => 1;
  public method Use(): int => this.F();
end A;
public class B: A
  public method F(): int => 2;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine((new B().Use()).ToString());
    Console.WriteLine((new B().F()).ToString());
    return 0;
  end Main;
end Program;
