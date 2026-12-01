//! case: s14_1_9316
//! doc: spec
//! section: 14.1
//! title: a generic class on a closed base reads the base field at the base argument, not its own T
//! rule: An **instantiation** of a generic declaration is the constructed type or constructed member obtained by substituting type arguments for its type parameters
//! cites: 14.1, 12.1
//! expect: run
//! output: 7
//!   10
//!   s
//!   7/10/s
//!   7/10/s
//!   7|10|7/10/s
//!   7|10|7/10/2.5
//!   7|10|7/10/True
//! issue: 10010
//! notes: Harvested from the #10010 review (rev-m29, probe q1_shadow; written fresh from 14.1). The
//!   base clause `Base<int>` is an instantiation site (14.1), so the inherited fields b_t and b_i are
//!   read at Base<int>: b_t is an int. Leaf's own type parameter is a different parameter of a different
//!   declaration (14.1: type parameters of declarations that do not nest share no scope), whatever its
//!   spelling, so it cannot change the base's layout, and Leaf's own l_t is still read at Leaf's T
//!   (string, double, bool across the three instantiations).
module Conf;
// trace: Leaf<T>'s base is Base<int>, so BT = b_t = 7 (the constructor passes 7), BI = b_i = 10. LT = l_t = T.
// trace: Leaf<string>("s"): 7, 10, s, "7/10/s". Both() renders $"{b_t}/{b_i}/{l_t}". Use2 adds "7|10|" in front.
// trace: Leaf<double>(2.5) gives "7|10|7/10/2.5"; Leaf<bool>(true) gives "7|10|7/10/True"

public class Base<T>
  protected b_t: T;
  protected b_i: int := 10;
  public constructor(t: T)
    b_t := t;
  end constructor;
end Base;

public class Leaf<T>: Base<int>
  protected l_t: T;
  public constructor(t: T)
    base(7);
    l_t := t;
  end constructor;
  public property BT: int => b_t;
  public property BI: int => b_i;
  public property LT: T => l_t;
  public method Both(): string => $"{b_t}/{b_i}/{l_t}";
end Leaf;

public class Program
  public static method Use<T>(l: Leaf<string>, x: T): string => l.Both();
  public static method Use2<T>(l: Leaf<T>): string => $"{l.BT}|{l.BI}|{l.Both()}";

  public static method Main()
    using var a := new Leaf<string>("s");
    Console.WriteLine(a.BT.ToString());
    Console.WriteLine(a.BI.ToString());
    Console.WriteLine(a.LT);
    Console.WriteLine(a.Both());
    Console.WriteLine(Use<int>(a, 3));
    Console.WriteLine(Use2<string>(a));
    using var b := new Leaf<double>(2.5);
    Console.WriteLine(Use2<double>(b));
    using var c := new Leaf<bool>(true);
    Console.WriteLine(Use2<bool>(c));
  end Main;
end Program;
