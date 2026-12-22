//! case: s12_1_9967
//! doc: spec
//! section: 12.1
//! title: an enclosing class overrides a private virtual member of its own nested base
//! rule: a `private` virtual member can be overridden only where [§11.6](#sec-nested-types) makes
//!   it visible, as in a derived class nested in the base class
//! cites: 12.1, 11.6
//! expect: run
//! output: 2
//! notes: Moved from the gtest control of #10839 (§11.6 access runs in both directions).
module Conf;
import System;
public class Outer: Outer.Inner
  public class Inner
    private virtual method F(): int => 1;
    public method Use(): int => this.F();
  end Inner;
  private override method F(): int => 2;
end Outer;
public class Program
  public static method Main(): int
    Console.WriteLine(new Outer().Use().ToString());
    return 0;
  end Main;
end Program;
