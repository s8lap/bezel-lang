//! case: s12_1_9969
//! doc: spec
//! section: 12.1
//! title: an `override` of a private non-virtual member of an imported base is rejected
//! rule: An `override` that matches no visible virtual member is a compile error, a `private
//!   override` whose only counterpart is a base class's `private` member included.
//! cites: 12.1
//! expect: reject
//! diagnostic: matches no virtual member
//! notes: rv-10839 probe x09.
module App;
import System;
import Lib;
public class D: Root
  private override method Q(): int => 2;
end D;
public class Program
  public static method Main(): int
    Console.WriteLine("ran");
    return 0;
  end Main;
end Program;
