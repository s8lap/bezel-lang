//! case: s12_5_9212
//! doc: spec
//! section: 12.5
//! title: a concrete class overriding one of two abstract function-type overloads is rejected
//! rule: `abstract` on a member declares it without a body; every concrete subclass
//!   must override it.
//! cites: 22.6
//! expect: reject
//! diagnostic: does not implement inherited abstract member
//! notes: rv-10932 probes/p09_functy
module Conf;
import System;
public abstract class A
  public abstract method F(f: (int) -> int): int;
  public abstract method F(f: (int) -> string): int;
end A;
public class D: A
  public override method F(f: (int) -> string): int => 2;
end D;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
