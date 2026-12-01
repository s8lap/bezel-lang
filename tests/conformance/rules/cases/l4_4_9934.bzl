//! case: l4_4_9934
//! doc: stdlib
//! section: 4.4
//! title: Array.Sort over an enum orders by the CompareTo that takes the enum, declared before an int
//!   overload
//! rule: for a concrete element type the natural-order comparer is that type's own `CompareTo`
//! cites: 4.4, 2.8, 10.5, 11.2
//! expect: run
//! stdout: 210
//! notes: Harvested from the #9444 review (rev-c08-9444, producer candidate enum_sort_self_overload_first);
//!   the admitting twin of l4_4_9920 with the matching overload declared first. CompareTo(other: Prio)
//!   returns 1 when int(this) < int(other), so ascending order (stdlib 2.8) is High, Medium, Low.
module Conf;

enum Prio: IComparable<Prio>
  Low, Medium, High;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
  public method CompareTo(other: int): int => 0;
end Prio;

public class Program
  public static method Main()
    using var a := new Array<Prio>(3, Prio.Low);
    a[0] := Prio.Low;
    a[1] := Prio.High;
    a[2] := Prio.Medium;
    a.Sort();
    Console.WriteLine(int(a[0]).ToString() + int(a[1]).ToString() + int(a[2]).ToString());
  end Main;
end Program;
