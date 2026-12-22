//! case: s12_1_9966
//! doc: spec
//! section: 12.1
//! title: an internal virtual member is overridden within its own module
//! rule: and an `internal` one only in the base's module.
//! cites: 12.1, 13.4
//! expect: run
//! output: 2
//! notes: rv-10839 probe s11.
module Conf;
import System;
public class A
  internal virtual method F(): int => 1;
  public method Use(): int => this.F();
end A;
public class B: A
  internal override method F(): int => 2;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine((new B().Use()).ToString());
    return 0;
  end Main;
end Program;
