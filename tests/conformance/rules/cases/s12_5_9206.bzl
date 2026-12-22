//! case: s12_5_9206
//! doc: spec
//! section: 12.5
//! title: a subclass outside the nest inherits a nested override of a private abstract
//! rule: A class that inherits an abstract member it cannot see
//!   ([§12.1](#sec-members-are-non-virtual-by-default)) cannot override it, so it must itself
//!   be `abstract`; a concrete one is a compile error naming the member.
//! cites: 12.5, 11.6
//! expect: run
//! output: 2
//! notes: Moved from the gtest control of #10839: no abstract member is left in C.
module Conf;
import System;
public abstract class A
  private abstract method F(): int;
  public method Use(): int => this.F();
  public class N: A
    private override method F(): int => 2;
  end N;
end A;
public class C: A.N
end C;
public class Program
  public static method Main(): int
    Console.WriteLine(new C().Use().ToString());
    return 0;
  end Main;
end Program;
