//! case: s12_1_9963
//! doc: spec
//! section: 12.1
//! title: a `private override` of a base class's private indexer is rejected
//! rule: An `override` that matches no visible virtual member is a compile error, a `private
//!   override` whose only counterpart is a base class's `private` member included.
//! cites: 12.1, 12.2
//! expect: reject
//! diagnostic: matches no virtual member
//! notes: rv-10839 probe s12.
module Conf;
import System;
public class A
  private virtual property this[i: int]: int => 1;
  public method Use(): int => this[0];
end A;
public class B: A
  private override property this[i: int]: int => 2;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine((new B().Use()).ToString());
    return 0;
  end Main;
end Program;
