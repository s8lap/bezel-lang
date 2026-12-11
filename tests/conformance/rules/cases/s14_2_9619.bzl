//! case: s14_2_9619
//! doc: spec
//! section: 14.2
//! title: bounds IA<long>, IA<int> select the exact-match instantiation for int and long arguments
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 14.2, 22.6
//! expect: run
//! stdout: int,long|int,long
//! notes: Harvested from rev-m61-ff2 (probe a7c_no_byte; #10112, fixed on the shared build). Class
//!   receiver only; the record-receiver probes are held for #10612.
module Conf;
// trace: e.Get(5): int is exact for IA<int>, long needs a conversion: "int". e.Get(5L): exact for
//   IA<long>: "long". The concrete twin a.Get gives the same. Output "int,long|int,long".
public interface IA<T>  method Get(v: T): string;  end IA;
public class Impl: IA<int>, IA<long>
  public constructor() end constructor;
  public method Get(v: int): string return "int"; end Get;
  public method Get(v: long): string return "long"; end Get;
end Impl;
public class Prog
  static method D<E>(e: E): string where E: IA<long>, IA<int>
    return e.Get(5) + "," + e.Get(5L);
  end D;
  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a) + "|" + a.Get(5) + "," + a.Get(5L));
  end Main;
end Prog;
