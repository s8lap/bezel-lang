//! case: s12_5_9213
//! doc: spec
//! section: 12.5
//! title: a concrete class overriding both abstract function-type overloads is called through the base
//! rule: `abstract` on a member declares it without a body; every concrete subclass
//!   must override it.
//! cites: 22.6
//! expect: run
//! stdout: 1 2
//! issue: 11296
//! notes: rv-10932 probes/p09b_functy_ok (accepting twin)
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public abstract class A
  public abstract method F(f: (int) -> int): int;
  public abstract method F(f: (int) -> string): int;
end A;
public class C: A
  public override method F(f: (int) -> string): int => 2;
  public override method F(f: (int) -> int): int => 1;
end C;
public class Program
  public static method Main(): int
    using var c := new C(); var a: A := c; var f: (int) -> int := lambda(x: int) => x; var g: (int) -> string := lambda(x: int) => "s"; Console.WriteLine($"{a.F(f)} {a.F(g)}");
    return 0;
  end Main;
end Program;
