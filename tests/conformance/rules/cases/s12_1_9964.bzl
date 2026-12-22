//! case: s12_1_9964
//! doc: spec
//! section: 12.1
//! title: a private override made in a nested subclass cannot be overridden again outside it
//! rule: a `private` virtual member can be overridden only where [§11.6](#sec-nested-types) makes
//!   it visible, as in a derived class nested in the base class
//! cites: 12.1, 11.6
//! expect: reject
//! diagnostic: matches no virtual member
//! notes: rv-10839 probe s13: N's F is private to N, and C is not nested in N.
module Conf;
import System;
public class A
  private virtual method F(): int => 1;
  public method Use(): int => this.F();
  public class N: A
    private override method F(): int => 2;
  end N;
end A;
public class C: A.N
  private override method F(): int => 3;
end C;
public class Program
  public static method Main(): int
    Console.WriteLine((new C().Use()).ToString());
    return 0;
  end Main;
end Program;
