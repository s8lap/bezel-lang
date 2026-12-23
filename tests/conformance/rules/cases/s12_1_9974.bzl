//! case: s12_1_9974
//! doc: spec
//! section: 12.1
//! title: virtual Dog and Dog? overloads overridden at two levels each keep their own slot
//! rule: Where the override's signature matches one such member exactly and others
//!   only through the `T`-to-`T?` widening above, it overrides the exact one
//!   alone
//! cites: 22.6
//! expect: run
//! stdout: 8 2 1 2
//! issue: 6723
//! notes: rv-10932 probes/p06_split_null_virt
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public class Dog
  public constructor()
  end constructor;
end Dog;
public class A
  public virtual method F(x: Dog): int => 8;
  public virtual method F(x: Dog?): int => 9;
  public method U1(d: Dog): int => this.F(d);
  public method U2(d: Dog?): int => this.F(d);
end A;
public class B: A
  public override method F(x: Dog?): int => 2;
end B;
public class C: B
  public override method F(x: Dog): int => 1;
end C;
public class Program
  public static method Main(): int
    using var d := new Dog(); using var c := new C(); using var b := new B(); var n: Dog? := d; Console.WriteLine($"{b.U1(d)} {b.U2(n)} {c.U1(d)} {c.U2(n)}");
    return 0;
  end Main;
end Program;
