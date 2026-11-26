//! case: l4_4_9924
//! doc: stdlib
//! section: 4.4
//! title: Sort with an explicit comparer is admitted for an enum that implements no IComparable
//! rule: public method Sort(comparer: (T, T) -> int);
//! cites: 4.4, 10.5
//! expect: run
//! stdout: 012
//! issue: 8652
module Conf;

public enum Prio
  Low, Medium, High;
end Prio;

public class Program
  public static method Main()
    using var a := new Array<Prio>(3, Prio.Low);
    a[0] := Prio.Low;
    a[1] := Prio.High;
    a[2] := Prio.Medium;
    a.Sort(lambda(x: Prio, y: Prio): int => int(x) - int(y));
    Console.WriteLine(int(a[0]).ToString() + int(a[1]).ToString() + int(a[2]).ToString());
  end Main;
end Program;
