//! case: s14_2_9617
//! doc: spec
//! section: 14.2
//! title: named and default arguments at each of two bounds of one generic interface
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 14.2, 22.5
//! expect: run
//! stdout: ab1,cd5,13,8
//! notes: Harvested from rev-m61-ff2 (probe a12_named_default; #10112, fixed on the shared build).
//!   Class receiver only; the record-receiver probes are held for #10612.
module Conf;
// trace: Get(v := "ab") = "ab" + 1 = "ab1" (default k := 1). Get("cd", k := 5) = "cd5". Get(v :=
//   10, k := 3) = 13. Get(7) = 7+1 = 8. Output "ab1,cd5,13,8".
public interface IA<T>  method Get(v: T, k: int := 1): T;  end IA;
public class Impl: IA<int>, IA<string>
  public constructor() end constructor;
  public method Get(v: int, k: int := 1): int return v + k; end Get;
  public method Get(v: string, k: int := 1): string return v + k.ToString(); end Get;
end Impl;
public class Prog
  static method D<E>(e: E): string where E: IA<int>, IA<string>
    return e.Get(v := "ab") + "," + e.Get("cd", k := 5) + "," + e.Get(v := 10, k := 3).ToString() + "," + e.Get(7).ToString();
  end D;
  public static method Main()
    var last := "";
    for var i in 0..<200 do
      using var a := new Impl();
      last := D<Impl>(a);
    end for;
    Console.WriteLine(last);
  end Main;
end Prog;
