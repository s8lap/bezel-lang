//! case: s12_1_9965
//! doc: spec
//! section: 12.1
//! title: a class nested in a generic base overrides its private virtual member
//! rule: a `private` virtual member can be overridden only where [§11.6](#sec-nested-types) makes
//!   it visible, as in a derived class nested in the base class
//! cites: 12.1, 11.6
//! expect: run
//! output: 2
//! notes: rv-10839 probe s16.
module Conf;
import System;
public class A<T>
  private virtual method F(): int => 1;
  public method Use(): int => this.F();
  public class N: A<int>
    private override method F(): int => 2;
  end N;
  public static method Mk(): int => new N().Use();
end A;
public class Program
  public static method Main(): int
    Console.WriteLine((A<int>.Mk()).ToString());
    return 0;
  end Main;
end Program;
