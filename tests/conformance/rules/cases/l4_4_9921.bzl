//! case: l4_4_9921
//! doc: stdlib
//! section: 4.4
//! title: Array<enum>.Sorted() orders by CompareTo and leaves the receiver unchanged
//! rule: natural-order comparer is that type's own `CompareTo`
//! cites: 4.4, 2.8, 10.5
//! expect: run
//! stdout: 021/210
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
  public static method Main()
    using var a := new Array<Prio>(3, Prio.Low);
    a[0] := Prio.Low;
    a[1] := Prio.High;
    a[2] := Prio.Medium;
    using var b := a.Sorted();
    Console.WriteLine(int(a[0]).ToString() + int(a[1]).ToString() + int(a[2]).ToString() + "/" + int(b[0]).ToString() + int(b[1]).ToString() + int(b[2]).ToString());
  end Main;
end Program;
