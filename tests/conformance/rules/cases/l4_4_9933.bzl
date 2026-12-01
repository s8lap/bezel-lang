//! case: l4_4_9933
//! doc: stdlib
//! section: 4.4
//! title: Array.Sort over a generic record uses the CompareTo taking the record, int overload first
//! rule: for a concrete element type the natural-order comparer is that type's own `CompareTo`
//! cites: 4.4, 2.8, 14.2, 11.2
//! expect: run
//! stdout: 210
//! issue: 9444
//! notes: Harvested from the #9444 review (rev-c08-9444, producer candidate generic_record_sort_overload_first).
//!   Fix boundary: the int overload is declared FIRST, so a lookup that takes the first CompareTo by name
//!   picks the wrong member. Only `CompareTo(other: W<T>)` matches `IComparable<W<T>>.CompareTo`
//!   (spec 11.2). It returns other.V - V, so ascending order is V = 2, 1, 0. Twin: l4_4_9932.
module Conf;

record W<T>(V: int, X: T): IComparable<W<T>>
  public method CompareTo(other: int): int => 0;
  public method CompareTo(other: W<T>): int => other.V - V;
end W;

public class Program
  public static method Main()
    using var a := new Array<W<string>>(3, new W<string>(0, "a"));
    a[0] := new W<string>(0, "a");
    a[1] := new W<string>(2, "b");
    a[2] := new W<string>(1, "c");
    a.Sort();
    Console.WriteLine(a[0].V.ToString() + a[1].V.ToString() + a[2].V.ToString());
  end Main;
end Program;
