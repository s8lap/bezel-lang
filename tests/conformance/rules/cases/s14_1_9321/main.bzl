//! case: s14_1_9321
//! doc: spec
//! section: 14.1
//! title: a subclass in another module reads a field of an imported generic base at the closed instantiation
//! rule: An **instantiation** of a generic declaration is the constructed type or constructed member obtained by substituting type arguments for its type parameters
//! cites: 14.1, 12.1, 13.4
//! expect: run
//! output: 20
//!   10
//!   10
//!   10
//! issue: 10010
//! notes: Harvested from the #10010 review (rev-m29, probe xm; written fresh from 14.1). The generic base
//!   A<T> lives in the imported module Lib, and the base clause `A<string>` in this module is an
//!   instantiation site (14.1), so the protected fields a_t and a_i are read at A<string>, from a
//!   non-generic subclass, from its generic method, and from a generic subclass D<T> whose T is unrelated.
module Main;
import Lib;
// trace: C("x"): a_i = 10. G<int>(5) returns a_i + this.a_i = 10 + 10 = 20. Use<int> and Use<bool> read CI = 10.
// trace: D<int>(4) reads DI = a_i = 10 through Use2

public class C: A<string>
  public constructor(t: string)
    base(t);
  end constructor;
  public property CI: int => a_i;
  public method G<T>(x: T): int => a_i + this.a_i;
end C;

public class D<T>: A<string>
  protected d_t: T;
  public constructor(t: T)
    base("dd");
    d_t := t;
  end constructor;
  public property DI: int => a_i;
end D;

public class Program
  public static method Use<T>(c: C, x: T): int => c.CI;
  public static method Use2<T>(d: D<T>): int => d.DI;

  public static method Main()
    using var c := new C("x");
    Console.WriteLine(c.G<int>(5).ToString());
    Console.WriteLine(Use<int>(c, 3).ToString());
    Console.WriteLine(Use<bool>(c, true).ToString());
    using var d := new D<int>(4);
    Console.WriteLine(Use2<int>(d).ToString());
  end Main;
end Program;
