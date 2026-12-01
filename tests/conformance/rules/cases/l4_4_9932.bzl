//! case: l4_4_9932
//! doc: stdlib
//! section: 4.4
//! title: Array.Sort over a generic record uses the CompareTo taking the record, declared first
//! rule: for a concrete element type the natural-order comparer is that type's own `CompareTo`
//! cites: 4.4, 2.8, 14.2, 11.2
//! expect: run
//! output: bca
//!   897
//! notes: Harvested from the #9444 review (rev-c08-9444, probe h); the admitting twin of l4_4_9933 (the
//!   matching overload is declared first here). `CompareTo(other: W<T>)` is the member that matches
//!   `IComparable<W<T>>.CompareTo` (spec 11.2), at either instantiation. It returns other.K - K, so
//!   a < b when a.K > b.K (stdlib 2.8) and ascending order is K = 2, 1, 0: ("b", 2), ("c", 1), ("a", 0)
//!   and (8, 2), (9, 1), (7, 0).
module Conf;

record W<T>(V: T, K: int): IComparable<W<T>>
  public method CompareTo(other: W<T>): int => other.K - K;
  public method CompareTo(other: int): int => 0;
end W;

public class Program
  public static method Main()
    using var a := new Array<W<string>>(3, new W<string>("a", 0));
    a[0] := new W<string>("a", 0);
    a[1] := new W<string>("b", 2);
    a[2] := new W<string>("c", 1);
    a.Sort();
    Console.WriteLine(a[0].V + a[1].V + a[2].V);
    using var b := new Array<W<int>>(3, new W<int>(0, 0));
    b[0] := new W<int>(7, 0);
    b[1] := new W<int>(8, 2);
    b[2] := new W<int>(9, 1);
    b.Sort();
    Console.WriteLine(b[0].V.ToString() + b[1].V.ToString() + b[2].V.ToString());
  end Main;
end Program;
