//! case: s14_2_9928
//! doc: spec
//! section: 14.2
//! title: a ?. read through a type parameter bound to a user interface reaches an inherited interface member
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 14.2, 7.5, 11.1
//! expect: run
//! output: 1
//!   -1
//!   hi
//!   none
//!   1
//!   -1
//! issue: 10022
//! notes: Harvested from the #10022 review (rev-c18, probe nullcond_user_iface_bounds_inherited_multi_chain).
//!   `T: IA` where IA extends IBase: the body's surface includes IBase's members through IA, so
//!   `e?.Id` and `e?.Hello()` resolve. The last two lines instantiate T at the interface itself.
module Conf;
// trace: Impl.Id is 1 and Hello() is "hi". P1<Impl>(a) = 1; P1<Impl>(null) = -1; P1b<Impl>(a) = hi;
// trace: P1b<Impl>(null) = none. With T = IA and ia := a the reads are 1; with null, -1

public interface IBase
  readonly property Id: int;
  method Hello(): string;
end IBase;

public interface IA: IBase
  readonly property A: string;
end IA;

public class Impl: IA
  public constructor()
  end constructor;
  public property Id: int => 1;
  public property A: string => "a";
  public method Hello(): string
    return "hi";
  end Hello;
end Impl;

public class Program
  static method P1<T>(e: T?): int where T: IA
    return e?.Id ?? -1;
  end P1;

  static method P1b<T>(e: T?): string where T: IA
    return e?.Hello() ?? "none";
  end P1b;

  public static method Main()
    using var a := new Impl();
    Console.WriteLine(P1<Impl>(a));
    Console.WriteLine(P1<Impl>(null));
    Console.WriteLine(P1b<Impl>(a));
    Console.WriteLine(P1b<Impl>(null));
    var ia: IA? := a;
    Console.WriteLine(P1<IA>(ia));
    Console.WriteLine(P1<IA>(null));
  end Main;
end Program;
