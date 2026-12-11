//! case: s14_2_9608
//! doc: spec
//! section: 14.2
//! title: a diamond reaching IGet at int via IX and at string via IY reads each call at its own
//!   instantiation
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 11.1, 14.2
//! expect: run
//! stdout: ab!,105,q!|ab!,105
//! notes: Harvested from rev-m61-ff2 (probe a2_diamond_two_paths; #10112, fixed on the shared
//!   build). Class receiver only; the record-receiver probes are held for #10612.
module Conf;
// trace: E: IX<int>, IY<string> carries IGet<int> and IGet<string>. D: e.Get("ab") = "ab!",
//   e.Get(5) = 105, e?.Get("q") = "q!". R with the bounds permuted: "ab!,105". The two joined
//   by |.
public interface IGet<T>  method Get(x: T): T;  end IGet;
public interface IX<T>: IGet<T>  method TagX(): int;  end IX;
public interface IY<T>: IGet<T>  method TagY(): int;  end IY;
public class C: IX<int>, IY<string>
  public constructor() end constructor;
  public method Get(x: int): int return x + 100; end Get;
  public method Get(x: string): string return x + "!"; end Get;
  public method TagX(): int return 1; end TagX;
  public method TagY(): int return 2; end TagY;
end C;
public class Prog
  static method D<E>(e: E): string where E: IX<int>, IY<string>
    return e.Get("ab") + "," + e.Get(5).ToString() + "," + (e?.Get("q") ?? "-");
  end D;
  static method R<E>(e: E): string where E: IY<string>, IX<int>
    return e.Get("ab") + "," + e.Get(5).ToString();
  end R;
  public static method Main()
    var last := "";
    for var i in 0..<200 do
      using var a := new C();
      last := D<C>(a) + "|" + R<C>(a);
    end for;
    Console.WriteLine(last);
  end Main;
end Prog;
