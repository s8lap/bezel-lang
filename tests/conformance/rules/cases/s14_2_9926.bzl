//! case: s14_2_9926
//! doc: spec
//! section: 14.2
//! title: Min and Max over a selector order by the CompareTo that takes the record, declared first
//! rule: **T is a record** that lists I (or any interface extending I) in its inheritance clause and
//!   declares matching members
//! cites: 14.2, 22.6, 2.8
//! expect: run
//! output: 5
//!   1
//! issue: 9976
//! notes: Admitting twin of the previous case with the two overloads swapped: the order is the same, so
//!   Min is 5 and Max, the element a with the least V, is 1. Harvested from the #9976 review
//!   (rev-m11m14).
module Conf;

record R(V: int): IComparable<R>
  public method CompareTo(other: R): int => other.V - V;
  public method CompareTo(other: int): int => 0;
end R;

public class Program
  public static method Main(): int
    using var a := new Array<int>(3, 0);
    a[0] := 1; a[1] := 5; a[2] := 3;
    Console.WriteLine(a.Min(lambda(x: int) => new R(x)).V.ToString());
    Console.WriteLine(a.Max(lambda(x: int) => new R(x)).V.ToString());
    return 0;
  end Main;
end Program;
