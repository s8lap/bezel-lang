//! case: l4_4_9923
//! doc: stdlib
//! section: 4.4
//! title: Array<byte-backed enum>.Sort() orders by CompareTo for every element width
//! rule: natural-order comparer is that type's own `CompareTo`
//! cites: 4.4, 10.5
//! expect: run
//! stdout: 200,5,1,1
//! issue: 8652
module Conf;

public enum Prio: byte, IComparable<Prio>
  Low := 1, Medium := 5, High := 200;
  public method CompareTo(other: Prio): int => int(other) - int(this);
end Prio;

public class Program
  public static method Main()
    using var a := new Array<Prio>(4, Prio.Low);
    a[0] := Prio.Low;
    a[1] := Prio.High;
    a[2] := Prio.Medium;
    a[3] := Prio.Low;
    a.Sort();
    Console.WriteLine(int(a[0]).ToString() + "," + int(a[1]).ToString() + "," + int(a[2]).ToString() + "," + int(a[3]).ToString());
  end Main;
end Program;
