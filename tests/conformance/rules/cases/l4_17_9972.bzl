//! case: l4_17_9972
//! doc: stdlib
//! section: 4.17
//! title: SortedSet and SortedDictionary over a byte enum order by its CompareTo, int overload first
//! rule: Ordering is defined by `K`'s `IComparable<K>.CompareTo`
//! cites: 4.17, 4.18, 2.8, 11.2, 10.3
//! expect: run
//! issue: 9397
//! output: 2103
//!   hml
//! notes: Harvested from the #9397 / #9444 review (rev-c08-9444, probe e). The enum's CompareTo returns 1
//!   when int(this) < int(other), so Low > Medium > High under the ordering (stdlib 2.8) and ascending
//!   order is High, Medium, Low = 2, 1, 0. The duplicate Add of High leaves one element, so Count is 3
//!   (stdlib 4.18: adding an equal element leaves the set unmodified).
module Conf;

enum Prio: byte, IComparable<Prio>
  Low, Medium, High;
  public method CompareTo(other: int): int => 0;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
end Prio;

public class Program
  public static method Main()
    using var s := new SortedSet<Prio>();
    s.Add(Prio.Low);
    s.Add(Prio.High);
    s.Add(Prio.Medium);
    s.Add(Prio.High);
    for var e in s do Console.Write(int(e).ToString()); end for;
    Console.WriteLine(s.Count.ToString());
    using var d := new SortedDictionary<Prio, string>();
    d.Add(Prio.Low, "l");
    d.Add(Prio.High, "h");
    d.Add(Prio.Medium, "m");
    for var kv in d do Console.Write(kv.Value); end for;
    Console.WriteLine();
  end Main;
end Program;
