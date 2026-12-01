//! case: s14_1_9311
//! doc: spec
//! section: 14.1
//! title: a multi-level derived class reads inherited fields of a closed generic base at that
//!   instantiation
//! rule: The declaring class and all classes derived from it
//! cites: 14.1, 12.1, 14.2
//! expect: run
//! output: 10
//!   1.5
//!   cc
//!   10/1.5/cc
//!   10/1.5/cc
//!   11
//!   10
//!   1.5
//!   dd
//!   11
//!   10
//!   2.5
//! issue: 9977
//! notes: A base clause is an instantiation site (§14.1), and a `protected` member is visible to every
//!   derived class (§14.2 visibility table), so a derived class reads an inherited field of a closed
//!   generic base in its property accessors, methods, constructor, `this.` and `base.` forms, with
//!   the value the base declared. Every field keeps its declared initial value whatever the type
//!   argument, so a_i is 10, b_d is 1.5, c_s is cc and BI is a_i + 1 = 11. The base parameter is
//!   spelled U in B so the reader's own parameter name never equals the base's T (the same-name case
//!   is the open issue #10010). Harvested from the #9977 review (rev-m17m18, probe p1).
module Conf;

public class A<T>
  protected a_t: T;
  protected a_i: int := 10;
  public constructor(t: T) a_t := t; end constructor;
end A;

public class B<U>: A<U>
  protected b_t: U;
  protected b_d: double := 1.5;
  public constructor(t: U) base(t); b_t := t; end constructor;
  public property BI: int => a_i + 1;
end B;

public class C: B<string>
  protected c_s: string := "cc";
  public constructor(t: string) base(t); end constructor;
  public property CI: int => a_i;
  public property CD: double => b_d;
  public property CS: string => c_s;
  public method M(): string => a_i.ToString() + "/" + b_d.ToString() + "/" + c_s;
  public method Q(): string => this.a_i.ToString() + "/" + base.b_d.ToString() + "/" + this.c_s;
end C;

public class D: B<int>
  protected d_s: string := "dd";
  public constructor(t: int) base(t); end constructor;
  public property DI: int => a_i;
  public property DD: double => b_d;
  public property DS: string => d_s;
end D;

public class E: B<double>
  public constructor(t: double) base(t); end constructor;
  public property EI: int => a_i;
  public property ET: double => a_t;
end E;

public class Program
  public static method Main()
    using var c := new C("x");
    Console.WriteLine(c.CI.ToString());
    Console.WriteLine(c.CD.ToString());
    Console.WriteLine(c.CS);
    Console.WriteLine(c.M());
    Console.WriteLine(c.Q());
    Console.WriteLine(c.BI.ToString());
    using var d := new D(5);
    Console.WriteLine(d.DI.ToString());
    Console.WriteLine(d.DD.ToString());
    Console.WriteLine(d.DS);
    Console.WriteLine(d.BI.ToString());
    using var e := new E(2.5);
    Console.WriteLine(e.EI.ToString());
    Console.WriteLine(e.ET.ToString());
  end Main;
end Program;
