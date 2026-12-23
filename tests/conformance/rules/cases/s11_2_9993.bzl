//! case: s11_2_9993
//! doc: spec
//! section: 11.2
//! title: an interface generic by-value method is not bound to the ref overload of another parameter
//! rule: the same parameter modifiers (`ref`, `out`, `owned`, `scoped`), parameter
//!   types that are exactly equal under the interface's substitution
//! cites: 22.6
//! expect: run
//! stdout: ok
//! issue: 11092
//! notes: rv-10932 probes/s13_gen_owned
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public class Dog
  public constructor()
  end constructor;
end Dog;
public interface I
  method Keep<X>(x: X, d: Dog): string;
end I;
public class A: I
  public method Keep<X>(x: X, ref d: Dog): string return "ref"; end Keep;
  public method Keep<X>(x: X, d: Dog): string => "ok";
end A;
public class Program
  public static method Main(): int
    using var s := new A(); using var d := new Dog(); var i: I := s; Console.WriteLine(i.Keep<int>(1, d));
    return 0;
  end Main;
end Program;
