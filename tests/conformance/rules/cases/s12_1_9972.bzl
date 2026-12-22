//! case: s12_1_9972
//! doc: spec
//! section: 12.1
//! title: an enclosing class overrides a private virtual beside a public overload of the name
//! rule: a `private` virtual member can be overridden only where [§11.6](#sec-nested-types) makes
//!   it visible, as in a derived class nested in the base class
//! cites: 12.1, 11.6
//! expect: run
//! output: 2
//! issue: 10933
//! notes: rv-10839 probe s02.
module Conf;
import System;
public class Outer: Outer.Inner
  public class Inner
    private virtual method F(s: string): int => 1;
    public virtual method F(x: int): int => 5;
    public method Use(): int => this.F("a");
  end Inner;
  private override method F(s: string): int => 2;
end Outer;
public class Program
  public static method Main(): int
    Console.WriteLine((new Outer().Use()).ToString());
    return 0;
  end Main;
end Program;
