//! case: s14_2_9996
//! doc: spec
//! section: 14.2
//! title: a generic-bound member's result initializes a target of the bound's argument type
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2, 5.1
//! expect: run
//! output: 3
//! issue: 10097
//! notes: Harvested from the c51 lane (r44-c51-10097) probes (c2); an admitting control.
module Conf;
// trace: E: IB<int>; IB<int>.Get(v: int): int, so `var n: int := e.Get(2)` is an identity; Impl.Get(2) = 3.
public interface IB<U>  method Get(v: U): U;  end IB;
public class Impl: IB<int>
  public constructor() end constructor;
  public method Get(v: int): int return v + 1; end Get;
end Impl;
public class Prog
  static method D<E>(e: E): int where E: IB<int>
    var n: int := e.Get(2);
    return n;
  end D;
  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
  end Main;
end Prog;
