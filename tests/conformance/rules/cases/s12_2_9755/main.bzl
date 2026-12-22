//! case: s12_2_9755
//! doc: spec
//! section: 12.2
//! title: an override chain over an imported internal virtual name keeps the base slot apart
//! rule: When a base member was invisible at the derived declaration site, the derived
//!   declaration creates a distinct member
//! cites: 12.2, 12.1, 13.4
//! expect: run
//! output: 1
//!   3
//! issue: 10918
//! notes: rv-10839 probe x04c.
module App;
import System;
import Lib;
public class D: Root
  public virtual method I(): int => 2;
  public method UseD(): int => this.I();
end D;
public class E: D
  public override method I(): int => 3;
end E;
public class Program
  public static method Main(): int
    Console.WriteLine((new E().UseI()).ToString());
    Console.WriteLine((new E().UseD()).ToString());
    return 0;
  end Main;
end Program;
