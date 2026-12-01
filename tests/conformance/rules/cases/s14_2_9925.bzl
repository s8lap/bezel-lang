//! case: s14_2_9925
//! doc: spec
//! section: 14.2
//! title: Min over a selector uses the CompareTo that takes the record when an int overload is declared
//!   first
//! rule: **T is a record** that lists I (or any interface extending I) in its inheritance clause and
//!   declares matching members
//! cites: 14.2, 22.6, 2.8
//! expect: run
//! output: 5
//! issue: 9976
//! notes: Only CompareTo(other: R) matches IComparable<R>. It orders a before b when b.V - a.V < 0, i.e.
//!   when a.V is the larger, so the least element is the largest V, 5. The int overload is not a
//!   conformance member and its constant 0 would have made the first element (1) the minimum.
//!   Harvested from the #9976 review (rev-m11m14); the case that pinned the fix is this declaration
//!   order.
module Conf;

record R(V: int): IComparable<R>
  public method CompareTo(other: int): int => 0;
  public method CompareTo(other: R): int => other.V - V;
end R;

public class Program
  public static method Main(): int
    using var a := new Array<int>(3, 0);
    a[0] := 1; a[1] := 5; a[2] := 3;
    Console.WriteLine(a.Min(lambda(x: int) => new R(x)).V.ToString());
    return 0;
  end Main;
end Program;
