//! case: l4_10_9973
//! doc: stdlib
//! section: 4.10
//! title: Set and Dictionary over an enum that declares CompareTo still iterate in insertion order
//! rule: Iteration over a `Set<T>` yields elements in **insertion order**
//! cites: 4.10, 4.8, 10.5
//! expect: run
//! output: 021
//!   3y
//!   02
//!   31
//! notes: Harvested from the #9397 review (rev-c08-9444, probe f), strengthened to print iteration order.
//!   Control for the SortedSet/SortedDictionary fix: hash containers do not consult CompareTo. The enum's
//!   CompareTo reverses the ordinal, so an order taken from CompareTo would print 120 / 20; insertion order
//!   (stdlib 4.10, 4.8) is Low, High, Medium (the second Add of High changes nothing) = 0, 2, 1, and for the
//!   dictionary Low, High = 0, 2.
module Conf;

enum Prio: IComparable<Prio>
  Low, Medium, High;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
end Prio;

public class Program
  public static method Main()
    using var s := new Set<Prio>();
    s.Add(Prio.Low);
    s.Add(Prio.High);
    s.Add(Prio.Medium);
    s.Add(Prio.High);
    for var e in s do Console.Write(int(e).ToString()); end for;
    Console.WriteLine();
    Console.WriteLine(s.Count.ToString() + (if s.Contains(Prio.Medium) then "y" else "n"));
    using var d := new Dictionary<Prio, int>();
    d.Add(Prio.Low, 1);
    d.Add(Prio.High, 3);
    for var kv in d do Console.Write(int(kv.Key).ToString()); end for;
    Console.WriteLine();
    Console.WriteLine(d[Prio.High].ToString() + d[Prio.Low].ToString());
  end Main;
end Program;
