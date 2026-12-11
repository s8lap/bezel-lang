//! case: s14_2_9618
//! doc: spec
//! section: 14.2
//! title: two type parameters each bounded by one generic interface are each read at their own
//!   bounds
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 14.2
//! expect: run
//! stdout: x?,y!,2,z!?
//! notes: Harvested from rev-m61-ff2 (probe a13_two_params; #10112, fixed on the shared build).
//!   Class receiver only; the record-receiver probes are held for #10612.
module Conf;
// trace: F: IA<string> over Only: f.Get("x") = "x?". E over Impl: e.Get("y") = "y!", e.Get(1) = 2,
//   and f.Get(e.Get("z")) = f.Get("z!") = "z!?". Output "x?,y!,2,z!?".
public interface IA<T>  method Get(v: T): T;  end IA;
public class Impl: IA<int>, IA<string>
  public constructor() end constructor;
  public method Get(v: int): int return v + 1; end Get;
  public method Get(v: string): string return v + "!"; end Get;
end Impl;
public class Only: IA<string>
  public constructor() end constructor;
  public method Get(v: string): string return v + "?"; end Get;
end Only;
public class Prog
  static method D<E, F>(e: E, f: F): string where E: IA<int>, IA<string> where F: IA<string>
    return f.Get("x") + "," + e.Get("y") + "," + e.Get(1).ToString() + "," + f.Get(e.Get("z"));
  end D;
  public static method Main()
    var last := "";
    for var i in 0..<200 do
      using var a := new Impl();
      using var o := new Only();
      last := D<Impl, Only>(a, o);
    end for;
    Console.WriteLine(last);
  end Main;
end Prog;
