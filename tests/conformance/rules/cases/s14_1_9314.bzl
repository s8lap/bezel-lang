//! case: s14_1_9314
//! doc: spec
//! section: 14.1
//! title: a derived class with its own generic method and parameter reads the generic base field
//! rule: The declaring class and all classes derived from it
//! cites: 14.1, 12.1, 14.2
//! expect: run
//! output: 10
//!   20
//!   10
//!   10
//!   10
//!   20
//! issue: 9977
//! notes: A base clause is an instantiation site (§14.1), and a `protected` member is visible to every
//!   derived class (§14.2 visibility table), so a derived class reads an inherited field of a closed
//!   generic base in its property accessors, methods, constructor, `this.` and `base.` forms, with
//!   the value the base declared. A generic method's own parameter (U) and a generic derived class's
//!   parameter (U) do not change the closed base A<string>: a_i is 10 throughout, H adds it twice
//!   (20), Use2 adds DI and DM (20). Harvested from the #9977 review (rev-m17m18, probe p5b).
module Conf;

public class A<T>
  protected a_t: T;
  protected a_i: int := 10;
  public constructor(t: T) a_t := t; end constructor;
end A;

public class C: A<string>
  public constructor(t: string) base(t); end constructor;
  public property CI: int => a_i;
  public method G<U>(x: U): int => a_i;
  public method H<U>(x: U): int => this.a_i + CI;
end C;

public class D<U>: A<string>
  protected d_t: U;
  public constructor(t: U) base("dd"); d_t := t; end constructor;
  public property DI: int => a_i;
  public method DM(): int => a_i;
end D;

public class Program
  public static method Use<U>(c: C, x: U): int => c.CI;
  public static method Use2<U>(d: D<U>): int => d.DI + d.DM();
  public static method Main()
    using var c := new C("x");
    Console.WriteLine(c.G<int>(5).ToString());
    Console.WriteLine(c.H<double>(5.0).ToString());
    Console.WriteLine(Use<int>(c, 3).ToString());
    Console.WriteLine(Use<bool>(c, true).ToString());
    using var d := new D<int>(4);
    Console.WriteLine(d.DI.ToString());
    Console.WriteLine(Use2<int>(d).ToString());
  end Main;
end Program;
