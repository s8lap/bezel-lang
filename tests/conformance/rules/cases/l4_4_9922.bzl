//! case: l4_4_9922
//! doc: stdlib
//! section: 4.4
//! title: Sort() and Sorted() in a generic IComparable<T> helper use the enum CompareTo
//! rule: natural-order comparer is that type's own `CompareTo`
//! cites: 4.4, 14.2, 10.5
//! expect: run
//! output: 210
//!   210
//! issue: 8652
module Conf;

public enum Prio: IComparable<Prio>
  Low, Medium, High;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
end Prio;

public class Program
  public static method SortIt<T>(a: Array<T>) where T: IComparable<T>
    a.Sort();
  end SortIt;

  public static method SortedIt<T>(a: Array<T>): owned Array<T> where T: IComparable<T>
    return a.Sorted();
  end SortedIt;

  public static method Main()
    using var a := new Array<Prio>(3, Prio.Low);
    a[0] := Prio.Low;
    a[1] := Prio.High;
    a[2] := Prio.Medium;
    using var b := SortedIt<Prio>(a);
    Console.WriteLine(int(b[0]).ToString() + int(b[1]).ToString() + int(b[2]).ToString());
    SortIt<Prio>(a);
    Console.WriteLine(int(a[0]).ToString() + int(a[1]).ToString() + int(a[2]).ToString());
  end Main;
end Program;
