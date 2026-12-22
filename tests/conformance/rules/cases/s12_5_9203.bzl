//! case: s12_5_9203
//! doc: spec
//! section: 12.5
//! title: a concrete class under a private abstract overload it cannot see is rejected
//! rule: A class that inherits an abstract member it cannot see
//!   ([§12.1](#sec-members-are-non-virtual-by-default)) cannot override it, so it must itself
//!   be `abstract`; a concrete one is a compile error naming the member.
//! cites: 12.5, 12.1
//! expect: reject
//! diagnostic: does not implement inherited abstract member
//! notes: rv-10839 probe t05: N overrides F(int) only, and C cannot see F().
module Conf;
import System;
public abstract class A
  private abstract method F(x: int): int;
  private abstract method F(): int;
  public method Use(): int => this.F();
  public abstract class N: A
    private override method F(x: int): int => 2;
  end N;
end A;
public class C: A.N
end C;
public class Program
  public static method Main(): int
    Console.WriteLine((new C().Use()).ToString());
    return 0;
  end Main;
end Program;
