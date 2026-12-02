//! case: s14_2_9997
//! doc: spec
//! section: 14.2
//! title: an inherited generic-ancestor member's result, at the extends link's argument, initializes an int
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2, 11.4, 5.1
//! expect: run
//! output: 42
//! issue: 10097
//! notes: Harvested from the c51 lane (r44-c51-10097) probes (c1); an admitting control.
module Conf;
// trace: T: IB, IB: IA<int>; IA<int>.Get(n: int): int is among IB's members, so e.Get(1) is an int; Impl.Get(1) = 1 + 41 = 42.
public interface IA<U>  method Get(n: U): U;  end IA;
public interface IB: IA<int>  method Get(s: string): string;  end IB;
public class Impl: IB
  public constructor() end constructor;
  public method Get(n: int): int return n + 41; end Get;
  public method Get(s: string): string return s + "!"; end Get;
end Impl;
public class Prog
  static method D<T>(e: T): int where T: IB
    var n: int := e.Get(1);
    return n;
  end D;
  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
  end Main;
end Prog;
