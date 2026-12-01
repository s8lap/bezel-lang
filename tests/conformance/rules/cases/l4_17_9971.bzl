//! case: l4_17_9971
//! doc: stdlib
//! section: 4.17
//! title: SortedSet and SortedDictionary over a record use the CompareTo taking the record, int overload first
//! rule: Ordering is defined by `K`'s `IComparable<K>.CompareTo`
//! cites: 4.17, 4.18, 2.8, 11.2
//! expect: run
//! issue: 9444
//! output: 321
//!   321
//! notes: Harvested from the #9444 review (rev-c08-9444, probe o). Only `CompareTo(other: R)` matches
//!   `IComparable<R>.CompareTo(other: T)` (spec 11.2: parameter types exactly equal under the
//!   substitution), so it is the ordering member however the overloads are declared. It reverses the
//!   natural order: a.CompareTo(b) = b.V - a.V is negative when a.V > b.V (stdlib 2.8: negative means
//!   a < b), so ascending order is V = 3, 2, 1.
module Conf;

record R(V: int): IComparable<R>
  public method CompareTo(other: int): int => 0;
  public method CompareTo(other: R): int => other.V - V;
end R;

public class Program
  public static method Main()
    using var s := new SortedSet<R>();
    s.Add(new R(1));
    s.Add(new R(3));
    s.Add(new R(2));
    for var e in s do Console.Write(e.V.ToString()); end for;
    Console.WriteLine();
    using var d := new SortedDictionary<R, int>();
    d.Add(new R(1), 1);
    d.Add(new R(3), 3);
    d.Add(new R(2), 2);
    for var kv in d do Console.Write(kv.Value.ToString()); end for;
    Console.WriteLine();
  end Main;
end Program;
