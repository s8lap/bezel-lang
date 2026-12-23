//! case: s12_5_9214
//! doc: spec
//! section: 12.5
//! title: a concrete class overriding one of two abstract IReadOnlyList overloads is rejected
//! rule: `abstract` on a member declares it without a body; every concrete subclass
//!   must override it.
//! cites: 22.6
//! expect: reject
//! diagnostic: does not implement inherited abstract member
//! notes: rv-10932 probes/p17_var
module Conf;
import System;
import System.Collections.Generic;
public abstract class A
  public abstract method F(x: IReadOnlyList<Object>): int;
  public abstract method F(x: IReadOnlyList<string>): int;
end A;
public class C: A
  public override method F(x: IReadOnlyList<Object>): int => 1;
end C;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
