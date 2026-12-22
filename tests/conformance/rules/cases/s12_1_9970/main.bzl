//! case: s12_1_9970
//! doc: spec
//! section: 12.1
//! title: a private virtual of an imported root is no override target through a middle module
//! rule: a `private` virtual member can be overridden only where [§11.6](#sec-nested-types) makes
//!   it visible, as in a derived class nested in the base class
//! cites: 12.1, 11.6, 13.4
//! expect: reject
//! diagnostic: matches no virtual member
//! notes: rv-10839 probe x17.
module App;
import System;
import Lib;
import Mid;
public class D: MidC
  private override method P(): int => 2;
end D;
public class Program
  public static method Main(): int
    Console.WriteLine((new D().Use()).ToString());
    return 0;
  end Main;
end Program;
