//! case: s14_2_9929
//! doc: spec
//! section: 14.2
//! title: a ?. read through two user interface bounds, and a ?. chain off a bound member
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 14.2, 7.5, 11.1
//! expect: run
//! output: 123
//!   -1001
//!   1
//!   -1
//! issue: 10022
//! notes: Harvested from the #10022 review (rev-c18, probe nullcond_user_iface_bounds_inherited_multi_chain).
//!   `T: IA, IB` carries the members of both bounds; `e?.A?.Length` chains a second `?.` off a
//!   string member read through the bound.
module Conf;
// trace: Impl.B = 22, Add(1) = 101, Id = 1, A = "a". P2(a) = 22 + 101 = 123; P2(null) = -1 + -1000 =
// trace: -1001. P3(a) = "a".Length = 1; P3(null) = -1

public interface IA
  readonly property Id: int;
  readonly property A: string;
  method Add(n: int): int;
end IA;

public interface IB
  readonly property B: int;
end IB;

public class Impl: IA, IB
  public constructor()
  end constructor;
  public property Id: int => 1;
  public property A: string => "a";
  public property B: int => 22;
  public method Add(n: int): int
    return n + 100;
  end Add;
end Impl;

public class Program
  static method P2<T>(e: T?): int where T: IA, IB
    return (e?.B ?? -1) + (e?.Add(1) ?? -1000);
  end P2;

  static method P3<T>(e: T?): int where T: IA
    return e?.A?.Length ?? -1;
  end P3;

  public static method Main()
    using var a := new Impl();
    Console.WriteLine(P2<Impl>(a));
    Console.WriteLine(P2<Impl>(null));
    Console.WriteLine(P3<Impl>(a));
    Console.WriteLine(P3<Impl>(null));
  end Main;
end Program;
