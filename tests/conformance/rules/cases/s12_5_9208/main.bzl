//! case: s12_5_9208
//! doc: spec
//! section: 12.5
//! title: a subclass of the exporter's implementation of an internal abstract is concrete
//! rule: A class that inherits an abstract member it cannot see
//!   ([§12.1](#sec-members-are-non-virtual-by-default)) cannot override it, so it must itself
//!   be `abstract`; a concrete one is a compile error naming the member.
//! cites: 12.5, 13.4
//! expect: run
//! output: 4
//! notes: Moved from the cross-module gtest control of #10839.
module App;
import System;
import Lib;
public class D: DoneI
end D;
public class Program
  public static method Main(): int
    Console.WriteLine(new D().Use().ToString());
    return 0;
  end Main;
end Program;
