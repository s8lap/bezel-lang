//! case: s14_1_9317
//! doc: spec
//! section: 14.1
//! title: fields of a two-level generic chain with swapped parameters are read at each base clause's arguments
//! rule: An **instantiation** of a generic declaration is the constructed type or constructed member obtained by substituting type arguments for its type parameters
//! cites: 14.1, 12.1
//! expect: run
//! output: 30 x 5
//!   30 x 5
//!   30 x 5
//!   30 y 9
//!   30 y 1.5
//! issue: 10010
//! notes: Harvested from the #10010 review (rev-m29, probe q2_chain; written fresh from 14.1). B<T, U>
//!   extends A<U>, so A's T is B's U (a swapped binding), and C: B<int, string> fixes A's T to string
//!   and B's T to int; E<T>: B<T, string> fixes A's T to string and leaves B's T as E's own. Each base
//!   clause is an instantiation site (14.1), so a_t is a string and b_t is read at the argument the
//!   clause gives it, at every reader, including generic callers whose own T differs.
module Conf;
// trace: C: a_i = 10, b_i = 20, so CI = 30; a_t = "x" (the constructor passes "x" through B to A); b_t = 5.
// trace: C prints "30 x 5" three times (directly, then through Use<bool> and Use<double>). E<int>(9): a_t = "y",
// trace: b_t = 9: "30 y 9". E<double>(1.5): "30 y 1.5"

public class A<T>
  protected a_t: T;
  protected a_i: int := 10;
  public constructor(t: T)
    a_t := t;
  end constructor;
end A;

public class B<T, U>: A<U>
  protected b_t: T;
  protected b_i: int := 20;
  public constructor(t: T, u: U)
    base(u);
    b_t := t;
  end constructor;
end B;

public class C: B<int, string>
  public constructor()
    base(5, "x");
  end constructor;
  public property CI: int => a_i + b_i;
  public property CT: string => a_t;
  public property CB: int => b_t;
end C;

public class E<T>: B<T, string>
  public constructor(t: T)
    base(t, "y");
  end constructor;
  public property EI: int => a_i + b_i;
  public property ET: string => a_t;
  public property EB: T => b_t;
end E;

public class Program
  public static method Use<T>(c: C, x: T): string => $"{c.CI} {c.CT} {c.CB}";
  public static method Use2<T>(e: E<T>): string => $"{e.EI} {e.ET} {e.EB}";

  public static method Main()
    using var c := new C();
    Console.WriteLine($"{c.CI} {c.CT} {c.CB}");
    Console.WriteLine(Use<bool>(c, true));
    Console.WriteLine(Use<double>(c, 1.5));
    using var e := new E<int>(9);
    Console.WriteLine(Use2<int>(e));
    using var f := new E<double>(1.5);
    Console.WriteLine(Use2<double>(f));
  end Main;
end Program;
