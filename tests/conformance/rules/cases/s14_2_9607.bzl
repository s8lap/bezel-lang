//! case: s14_2_9607
//! doc: spec
//! section: 14.2
//! title: bounds IX<int,string> and IX<string,int> inheriting IGet at permuted arguments are each
//!   read
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 11.2, 14.2
//! expect: run
//! stdout: ab!,106,3|cd!,108|-,1
//! notes: Harvested from rev-m61-ff2 (probe a1_permuted_derived; #10112, fixed on the shared
//!   build). Class receiver only; the record-receiver probes are held for #10612.
module Conf;
// trace: IX<U,V> extends IGet<V>, so E: IX<int,string> carries IGet<string> and E: IX<string,int>
//   carries IGet<int>. D: e.Get("ab") is Get(string) = "ab!"; e.Get(5) is Get(int) = 105, +1 =
//   106; "ab!".Length 3: "ab!,106,3". N<C>(a): "cd!" and 107+1 = 108: "cd!,108". N<C>(null):
//   both ?. give null: "-" and 0+1: "-,1".
public interface IGet<T>  method Get(x: T): T;  end IGet;
public interface IX<U, V>: IGet<V>  method Tag(): int;  end IX;
public class C: IX<int, string>, IX<string, int>
  public constructor() end constructor;
  public method Get(x: int): int return x + 100; end Get;
  public method Get(x: string): string return x + "!"; end Get;
  public method Tag(): int return 0; end Tag;
end C;
public class Prog
  static method D<E>(e: E): string where E: IX<int, string>, IX<string, int>
    var s := e.Get("ab");
    var n := e.Get(5);
    return s + "," + (n + 1).ToString() + "," + s.Length.ToString();
  end D;
  static method N<E>(e: E?): string where E: IX<string, int>, IX<int, string>
    var s := e?.Get("cd");
    var n := e?.Get(7);
    return (s ?? "-") + "," + ((n ?? 0) + 1).ToString();
  end N;
  public static method Main()
    var last := "";
    for var i in 0..<200 do
      using var a := new C();
      last := D<C>(a) + "|" + N<C>(a) + "|" + N<C>(null);
    end for;
    Console.WriteLine(last);
  end Main;
end Prog;
