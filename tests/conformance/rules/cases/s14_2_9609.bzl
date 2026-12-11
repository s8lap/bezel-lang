//! case: s14_2_9609
//! doc: spec
//! section: 14.2
//! title: a bound IX<T> extending IGet<Array<T>> at two instantiations reads each Get at its own
//!   element type
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which
//!   conformance category T belongs to
//! cites: 11.2, 14.2
//! expect: run
//! stdout: 2000,10
//! notes: Harvested from rev-m61-ff2 (probe a3_derived_nested_arg; #10112, fixed on the shared
//!   build). Class receiver only; the record-receiver probes are held for #10612.
module Conf;
// trace: E: IX<int>, IX<string> carries IGet<Array<int>> and IGet<Array<string>>. xs has 2
//   strings: Get(Array<string>) = 2*1000 = 2000. ys has 1 int: Get(Array<int>) = 1*10 = 10.
//   Output "2000,10".
public interface IGet<T>  method Get(x: T): int;  end IGet;
public interface IX<T>: IGet<Array<T>>  method Tag(): int;  end IX;
public class C: IX<int>, IX<string>
  public constructor() end constructor;
  public method Get(x: Array<int>): int return x.Count * 10; end Get;
  public method Get(x: Array<string>): int return x.Count * 1000; end Get;
  public method Tag(): int return 0; end Tag;
end C;
public class Prog
  static method D<E>(e: E): string where E: IX<int>, IX<string>
    var xs := new Array<string>();
    xs.Add("a"); xs.Add("b");
    var ys := new Array<int>();
    ys.Add(1);
    return e.Get(xs).ToString() + "," + e.Get(ys).ToString();
  end D;
  public static method Main()
    var last := "";
    for var i in 0..<200 do
      using var a := new C();
      last := D<C>(a);
    end for;
    Console.WriteLine(last);
  end Main;
end Prog;
