//! case: l2_2_9610
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Math.Max over an enum with a reversed CompareTo order by CompareTo
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise; `Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 14.2, 10.5
//! expect: run
//! output: 2
//!   0
//! issue: 9521
//! notes: Harvested from the #9521 review (r43-rev-c210-9521, probe p11, first two calls only; the Clamp call is not harvested, see the handback). Trace: Low.CompareTo(High) = 1 > 0, so Min(Low, High) returns the second argument High (2), and Max(Low, High) returns the first, Low (0).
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
    var a := Math.Min(Prio.Low, Prio.High);
    Console.WriteLine(int(a).ToString());
    var b := Math.Max(Prio.Low, Prio.High);
    Console.WriteLine(int(b).ToString());
    return 0;
  end Main;
end Program;
