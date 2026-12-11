//! case: s14_2_9620
//! doc: spec
//! section: 14.2
//! title: a class-typed argument and a string argument select the two bounds of IA at class
//!   instantiations
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 11.1, 14.2
//! expect: run
//! stdout: 403|403,10
//! notes: Harvested from rev-m61-ff2 (probe b5_class_ptr_ptr; #10112, fixed on the shared build).
//!   Class receiver only; the record-receiver probes are held for #10612.
module Conf;
// trace: D at E: IA<string>: Get("abcd") = 4*100+3 = 403. D2: e.Get("abcd") = 403 and e.Get(it)
//   with it.N = 7: 7+3 = 10. Output "403|403,10".
public class Item
  public readonly N: int;
  public constructor(n: int) N := n; end constructor;
end Item;
public interface IA<T>  method Get(v: T): int;  end IA;
public class C: IA<Item>, IA<string>
  public constructor() end constructor;
  public method Get(v: Item): int return v.N + 3; end Get;
  public method Get(v: string): int return v.Length * 100 + 3; end Get;
end C;
public class Prog
  static method D<E>(e: E): int where E: IA<string>
    return e.Get("abcd");
  end D;
  static method D2<E>(e: E): string where E: IA<Item>, IA<string>
    using var it := new Item(7);
    return e.Get("abcd").ToString() + "," + e.Get(it).ToString();
  end D2;
  public static method Main()
    var last := "";
    for var i in 0..<200 do
      using var c := new C();
      last := D<C>(c).ToString() + "|" + D2<C>(c);
    end for;
    Console.WriteLine(last);
  end Main;
end Prog;
