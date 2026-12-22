//! case: s12_2_9754
//! doc: spec
//! section: 12.2
//! title: a derived virtual does not take the slot of a base virtual it cannot see
//! rule: When a base member was invisible at the derived declaration site, the derived
//!   declaration creates a distinct member
//! cites: 12.2, 12.1
//! expect: run
//! output: 1
//!   2
//! issue: 10918
//! notes: rv-10839 probe s06c.
module Conf;
import System;
public class A
  private virtual method F(): int => 1;
  public method Use(): int => this.F();
end A;
public class B: A
  public virtual method F(): int => 2;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine((new B().Use()).ToString());
    Console.WriteLine((new B().F()).ToString());
    return 0;
  end Main;
end Program;
