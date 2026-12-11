//! case: s14_2_9614
//! doc: spec
//! section: 14.2
//! title: bound calls inside lambdas read the bound the argument type selects
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 14.2, 27.3
//! expect: run
//! stdout: ab!,10,4
//! notes: Harvested from rev-m61-ff2 (probe a5_closure; #10112, fixed on the shared build). Class
//!   receiver only; the record-receiver probes are held for #10612.
module Conf;
// trace: E: IA<int>, IA<string>. f("ab") = Get(string) = "ab!". g(4) = Get(int) 5, times 2 = 10.
//   h("xyz") = "xyz!".Length = 4. Output "ab!,10,4".
public interface IA<T>  method Get(v: T): T;  end IA;
public class Impl: IA<int>, IA<string>
  public constructor() end constructor;
  public method Get(v: int): int return v + 1; end Get;
  public method Get(v: string): string return v + "!"; end Get;
end Impl;
public class Prog
  static method D<E>(e: E): string where E: IA<int>, IA<string>
    var f := lambda(s: string) => e.Get(s);
    var g := lambda(n: int) => e.Get(n) * 2;
    var h: (string) -> int := lambda(s: string) => e.Get(s).Length;
    return f("ab") + "," + g(4).ToString() + "," + h("xyz").ToString();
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
