//! case: s11_1_7208
//! doc: spec
//! section: 11.1
//! title: an override keeping the exact parameter fills one of two interface obligations from a generic pair
//! rule: So the class is well-formed exactly when one member set satisfies every
//!   obligation
//! cites: 11.2, 12.1
//! expect: run
//! stdout: 3 2 3 2
//! issue: 11096
//! notes: rv-10932 probes/w11_ctl_exact
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public class Dog
  public constructor()
  end constructor;
end Dog;
public class Cat
  public constructor()
  end constructor;
end Cat;
public interface IC<T>
  method Put(x: T): int;
end IC;
public class B: IC<Dog>, IC<Cat>
  public virtual method Put(x: Dog): int => 1;
  public virtual method Put(x: Cat): int => 2;
end B;
public class D: B
  public override method Put(x: Dog): int => 3;
end D;
public class Program
  public static method Main(): int
    using var g := new Dog(); using var c := new Cat(); using var d := new D(); var i: IC<Dog> := d; var s: IC<Cat> := d; var b: B := d; Console.WriteLine($"{i.Put(g)} {s.Put(c)} {b.Put(g)} {b.Put(c)}");
    return 0;
  end Main;
end Program;
