//! case: s12_5_9207
//! doc: spec
//! section: 12.5
//! title: an imported generic nested class implements a private abstract of its outer class
//! rule: A class that inherits an abstract member it cannot see
//!   ([§12.1](#sec-members-are-non-virtual-by-default)) cannot override it, so it must itself
//!   be `abstract`; a concrete one is a compile error naming the member.
//! cites: 12.5, 11.6
//! expect: run
//! output: 2
//!   3
//! notes: rv-10839 probe x18.
module App;
import System;
import Lib;

public class Program
  public static method Main(): int
    Console.WriteLine((new Out.N<string>().Use()).ToString());
    Console.WriteLine((new Out.N<string>().V("a")).ToString());
    return 0;
  end Main;
end Program;
