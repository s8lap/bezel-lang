//! case: s14_2_9621
//! doc: spec
//! section: 14.2
//! title: one bound IA<string> on a class implementing IA at int and string reads the string
//!   instance
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 11.1, 14.2
//! expect: run
//! stdout: ab3
//! notes: Harvested from rev-m61-ff2 (probe a10h_class_twin; #10112, fixed on the shared build).
//!   Class receiver only; the record-receiver probes are held for #10612.
module Conf;
// trace: R(3): D<R> with E: IA<string> calls e.Get("ab") = "ab" + K.ToString() = "ab3". Output
//   "ab3".
public interface IA<T>  method Get(v: T): T;  end IA;
public class R: IA<int>, IA<string>
  public readonly K: int;
  public constructor(k: int) K := k; end constructor;
  public method Get(v: int): int return v + K; end Get;
  public method Get(v: string): string return v + K.ToString(); end Get;
end R;
public class Prog
  static method D<E>(e: E): string where E: IA<string>
    return e.Get("ab");
  end D;
  public static method Main()
    var last := "";
    for var i in 0..<200 do
      using var r := new R(3);
      last := D<R>(r);
    end for;
    Console.WriteLine(last);
  end Main;
end Prog;
