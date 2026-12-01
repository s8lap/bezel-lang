//! case: s14_1_9312
//! doc: spec
//! section: 14.1
//! title: an open generic derived class and its closed subclass read the generic base fields
//! rule: The declaring class and all classes derived from it
//! cites: 14.1, 12.1, 14.2
//! expect: run
//! output: 10
//!   as
//!   mm
//!   10as10
//!   mm
//!   10
//!   as
//!   7
//!   10as10
//!   10
//!   asnn
//!   10as
//!   10
//!   nn
//! issue: 9977
//! notes: A base clause is an instantiation site (§14.1), and a `protected` member is visible to every
//!   derived class (§14.2 visibility table), so a derived class reads an inherited field of a closed
//!   generic base in its property accessors, methods, constructor, `this.` and `base.` forms, with
//!   the value the base declared. M<string> and M<int> read the same declared int and string fields
//!   (10, as), M's own field m_u carries the argument (mm, 7), and N: M<string> composes them (asnn).
//!   Harvested from the #9977 review (rev-m17m18, probe p2).
module Conf;

public class A<T>
  protected a_t: T;
  protected a_i: int := 10;
  protected a_s: string := "as";
  public constructor(t: T) a_t := t; end constructor;
  public property AT: T => a_t;
end A;

public class M<U>: A<U>
  protected m_u: U;
  public constructor(u: U) base(u); m_u := u; end constructor;
  public property MI: int => a_i;
  public property MS: string => this.a_s;
  public property MU: U => m_u;
  public method X(): string => a_i.ToString() + a_s + base.a_i.ToString();
end M;

public class N: M<string>
  public constructor(u: string) base(u); end constructor;
  public property NI: int => a_i;
  public property NS: string => a_s + m_u;
  public method Y(): string => this.a_i.ToString() + base.a_s;
end N;

public class Program
  public static method Main()
    using var m := new M<string>("mm");
    Console.WriteLine(m.MI.ToString());
    Console.WriteLine(m.MS);
    Console.WriteLine(m.MU);
    Console.WriteLine(m.X());
    Console.WriteLine(m.AT);
    using var mi := new M<int>(7);
    Console.WriteLine(mi.MI.ToString());
    Console.WriteLine(mi.MS);
    Console.WriteLine(mi.MU.ToString());
    Console.WriteLine(mi.X());
    using var n := new N("nn");
    Console.WriteLine(n.NI.ToString());
    Console.WriteLine(n.NS);
    Console.WriteLine(n.Y());
    Console.WriteLine(n.MI.ToString());
    Console.WriteLine(n.AT);
  end Main;
end Program;
