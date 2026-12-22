//! case: s12_5_9204
//! doc: spec
//! section: 12.5
//! title: a concrete class under an imported internal abstract member is rejected
//! rule: A class that inherits an abstract member it cannot see
//!   ([§12.1](#sec-members-are-non-virtual-by-default)) cannot override it, so it must itself
//!   be `abstract`; a concrete one is a compile error naming the member.
//! cites: 12.5, 13.4
//! expect: reject
//! diagnostic: does not implement inherited abstract member
//! notes: rv-10839 probe t06.
module App;
import System;
import Lib;
public class D: AbsI
end D;
public class Program
  public static method Main(): int
    Console.WriteLine((new D().Use()).ToString());
    return 0;
  end Main;
end Program;
