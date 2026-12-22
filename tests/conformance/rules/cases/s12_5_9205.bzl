//! case: s12_5_9205
//! doc: spec
//! section: 12.5
//! title: a closed class may inherit an abstract member it cannot see
//! rule: A class that inherits an abstract member it cannot see
//!   ([§12.1](#sec-members-are-non-virtual-by-default)) cannot override it, so it must itself
//!   be `abstract`; a concrete one is a compile error naming the member.
//! cites: 12.5, 11.7
//! expect: run
//! output: ok
//! notes: rv-10839 probe s05. §11.7: a `closed` class is a closed abstract class.
module Conf;
import System;
public abstract class A
  private abstract method F(): int;
end A;
public closed class C: A
end C;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
