//! case: s14_1_9318
//! doc: spec
//! section: 14.1
//! title: a base whose argument wraps the subclass's type parameter is read at that wrapped instantiation
//! rule: An **instantiation** of a generic declaration is the constructed type or constructed member obtained by substituting type arguments for its type parameters
//! cites: 14.1, 12.1
//! expect: run
//! output: 1004
//!   1004
//!   1003
//!   1003
//! issue: 10010
//! notes: Harvested from the #10010 review (rev-m29, probe q3_wrapped; written fresh from 14.1). N's
//!   base clause is the closed Base<Pair<string>> and W<T>'s is Base<Pair<T>> (an instantiation site
//!   forms the constructed type, 14.1), so b_t is a Pair and b_t.Second an int, while the reader's own
//!   T (int, bool or string at the callers) names no part of the base's layout.
module Conf;
// trace: N: b_i = 10, b_t = Pair("p", 4), so NI * 100 + NS = 1004; Use<int> and Use<bool> both give 1004.
// trace: W<int>(5) and W<string>("z"): b_t = Pair(t, 3), so WI * 100 + WS = 1003 for both

public record Pair<T>(First: T, Second: int);

public class Base<T>
  protected b_t: T;
  protected b_i: int := 10;
  public constructor(t: T)
    b_t := t;
  end constructor;
end Base;

public class W<T>: Base<Pair<T>>
  public constructor(t: T)
    base(new Pair<T>(t, 3));
  end constructor;
  public property WI: int => b_i;
  public property WS: int => b_t.Second;
end W;

public class N: Base<Pair<string>>
  public constructor()
    base(new Pair<string>("p", 4));
  end constructor;
  public property NI: int => b_i;
  public property NS: int => b_t.Second;
end N;

public class Program
  public static method Use<T>(n: N, x: T): int => n.NI * 100 + n.NS;
  public static method Use2<T>(w: W<T>): int => w.WI * 100 + w.WS;

  public static method Main()
    using var n := new N();
    Console.WriteLine(Use<int>(n, 1).ToString());
    Console.WriteLine(Use<bool>(n, true).ToString());
    using var w := new W<int>(5);
    Console.WriteLine(Use2<int>(w).ToString());
    using var w2 := new W<string>("z");
    Console.WriteLine(Use2<string>(w2).ToString());
  end Main;
end Program;
