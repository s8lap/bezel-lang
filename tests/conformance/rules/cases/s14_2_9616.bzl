//! case: s14_2_9616
//! doc: spec
//! section: 14.2
//! title: bounds IA<int?> and IA<int> pick the exact-match member for int, int? and null arguments
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 14.2, 22.6
//! expect: run
//! stdout: int:5,nullable:-1,nullable:-1|int:5,nullable:-1,nullable:-1
//! notes: Harvested from rev-m61-ff2 (probe a8_nullable_arg; #10112, fixed on the shared build).
//!   Class receiver only; the record-receiver probes are held for #10612.
module Conf;
// trace: Get(5): both int? and int are applicable, int is the exact match: "int:5". Get(m) with m:
//   int? applies only to Get(int?): "nullable:-1" (v ?? -1). Get(null) applies only to
//   Get(int?): "nullable:-1". The concrete twin a.Get calls resolve identically. Output
//   "int:5,nullable:-1,nullable:-1|" and the same.
public interface IA<T>  method Get(v: T): string;  end IA;
public class Impl: IA<int?>, IA<int>
  public constructor() end constructor;
  public method Get(v: int?): string return "nullable:" + (v ?? -1).ToString(); end Get;
  public method Get(v: int): string return "int:" + v.ToString(); end Get;
end Impl;
public class Prog
  static method D<E>(e: E): string where E: IA<int?>, IA<int>
    var m: int? := null;
    return e.Get(5) + "," + e.Get(m) + "," + e.Get(null);
  end D;
  public static method Main()
    using var a := new Impl();
    var m: int? := null;
    Console.WriteLine(D<Impl>(a) + "|" + a.Get(5) + "," + a.Get(m) + "," + a.Get(null));
  end Main;
end Prog;
