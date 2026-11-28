//! case: l5_1_9613
//! doc: stdlib
//! section: 5.1
//! title: Min and Max over a conforming enum are typed the element, so the result is assignable
//! rule: public method Min(): T;
//! cites: 5.1, 14.2
//! expect: run
//! stdout: 1 0
//! issue: 9521
//! notes: Harvested from the #9521 review (r43-rev-c210-9521, probe p05). `Min(): T` makes `mn` an element of Prio, so `mn := Prio.Medium` is legal. Trace: Max over [Low, High, Medium] under the reversed CompareTo is Low (0); mn is reassigned to Medium (1) before printing. Output 1 0.
module Conf;

public enum Prio: IComparable<Prio>
  Low, Medium, High;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
end Prio;

public class Program
  public static method Main(): int
    using var a := new Array<Prio>(3, Prio.Low);
    a[0] := Prio.Low;
    a[1] := Prio.High;
    a[2] := Prio.Medium;
    var mn := a.Min();
    var mx := a.Max();
    mn := Prio.Medium;
    Console.WriteLine(int(mn).ToString() + " " + int(mx).ToString());
    return 0;
  end Main;
end Program;
