//! case: s12_5_9211
//! doc: spec
//! section: 12.5
//! title: a concrete class overriding only the int? member of an int and int? abstract pair is rejected
//! rule: `abstract` on a member declares it without a body; every concrete subclass
//!   must override it.
//! cites: 12.1
//! expect: reject
//! diagnostic: does not implement inherited abstract member
//! notes: rv-10932 probes/p28_int_null
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public abstract class A
  public abstract method F(x: int): int;
  public abstract method F(x: int?): int;
  public method U(): int => this.F(1);
end A;
public class C: A
  public override method F(x: int?): int => 2;
end C;
public class Program
  public static method Main(): int
    using var c := new C(); Console.WriteLine($"{c.U()}");
    return 0;
  end Main;
end Program;
