//! case: l5_1_9612
//! doc: stdlib
//! section: 5.1
//! title: MinOrNull and Max through a generic T: IComparable<T> over an enum follow its CompareTo
//! rule: public method MinOrNull(): T?;
//! cites: 5.1, 2.8, 14.2
//! expect: run
//! output: 2
//!   0
//! issue: 9503
//! notes: Harvested from the #9521 review (r43-rev-c210-9521, probe p15). Smallest<T> and Largest<T> instantiate at Prio, which conforms (14.2 rule 4). Trace as l5_1_9610: High < Medium < Low, so over [Low, High, Medium] the smallest is High (2) and the largest is Low (0).
module Conf;

public enum Prio: IComparable<Prio>
  Low, Medium, High;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
end Prio;

public class Program
  public static method Smallest<T>(a: Array<T>): T? where T: IComparable<T> =>
    a.MinOrNull();
  public static method Largest<T>(a: Array<T>): T where T: IComparable<T> =>
    a.Max();
  public static method Main(): int
    using var a := new Array<Prio>(3, Prio.Low);
    a[0] := Prio.Low;
    a[1] := Prio.High;
    a[2] := Prio.Medium;
    var lo := Smallest<Prio>(a);
    Console.WriteLine(int(lo!).ToString());
    var hi := Largest<Prio>(a);
    Console.WriteLine(int(hi).ToString());
    return 0;
  end Main;
end Program;
