//! case: s12_5_9209
//! doc: spec
//! section: 12.5
//! title: a concrete class that overrides one of two same-arity abstract overloads is rejected
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override
//!   it.
//! cites: 12.5
//! expect: reject
//! diagnostic: does not implement inherited abstract member
//! issue: 10932
//! notes: rv-10839 probe s23.
module Conf;
import System;
public abstract class A
  protected abstract method F(x: int): int;
  protected abstract method F(x: long): int;
  public method Use(): int => this.F(5L);
end A;
public class N: A
  protected override method F(x: int): int => 2;
end N;
public class Program
  public static method Main(): int
    Console.WriteLine((new N().Use()).ToString());
    return 0;
  end Main;
end Program;
