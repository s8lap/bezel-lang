//! case: s12_1_9973
//! doc: spec
//! section: 12.1
//! title: split abstract Dog and Dog? overloads are each filled by the exactly matching override
//! rule: Where the override's signature matches one such member exactly and others
//!   only through the `T`-to-`T?` widening above, it overrides the exact one
//!   alone
//! cites: 12.5
//! expect: run
//! stdout: 1 2
//! issue: 6723
//! notes: rv-10932 probes/p05_split_null_abs
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public class Dog
  public constructor()
  end constructor;
end Dog;
public abstract class A
  public abstract method F(x: Dog): int;
  public abstract method F(x: Dog?): int;
  public method U1(d: Dog): int => this.F(d);
  public method U2(d: Dog?): int => this.F(d);
end A;
public abstract class B: A
  public override method F(x: Dog?): int => 2;
end B;
public class C: B
  public override method F(x: Dog): int => 1;
end C;
public class Program
  public static method Main(): int
    using var d := new Dog(); using var c := new C(); var n: Dog? := d; Console.WriteLine($"{c.U1(d)} {c.U2(n)}");
    return 0;
  end Main;
end Program;
