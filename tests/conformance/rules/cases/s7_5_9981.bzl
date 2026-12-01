//! case: s7_5_9981
//! doc: spec
//! section: 7.5
//! title: a null-conditional call on a T? receiver resolves a member of the second bound
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 14.2
//! expect: run
//! output: x!
//!   null
//! issue: 10039
//! notes: Harvested from the rev-m43 (#10039) review (probe g_nullcond_other_bound_run; written fresh from
//!   7.5 (x?.M resolves M as x.M does))
module Conf;
// trace: D<Impl>(a): e is non-null, e?.Get("x") performs the call; only IB.Get(string) is applicable: "x!". D<Impl>(null): the result is null, r ?? "null" prints null.

public interface IA
  method Get(n: int): int;
end IA;

public interface IB
  method Get(s: string): string;
end IB;

public class Impl: IA, IB
  public method Get(n: int): int
    return n + 1;
  end Get;
  public method Get(s: string): string
    return s + "!";
  end Get;
end Impl;

public class Prog
  public static method D<T>(e: T?): string where T: IA, IB
    var r := e?.Get("x");
    return r ?? "null";
  end D;
  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
    Console.WriteLine(D<Impl>(null));
  end Main;
end Prog;
