//! case: l2_2_9902
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Math.Max over a byte-backed enum with a reversing
//!   CompareTo follow CompareTo
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 2.2, 2.8
//! expect: run
//! stdout: 200 10 10
//! notes: Harvested from the #9443 review (r43-rev-m198-9443,
//!   probes/bis/only0). Trace: CompareTo returns 1 when this has the smaller
//!   underlying value. Min(Low = 10, High = 200): Low.CompareTo(High) = 1 > 0, so
//!   b, High (200); Max(Low, High): 1 >= 0, so a, Low (10); Min(Medium = 5, Low =
//!   10): 1 > 0, so b, Low (10). The underlying-value order would print 10 200 5.
module Conf;

import System;

// CompareTo reverses the order of the underlying values.
public enum Prio: byte, IComparable<Prio>
  Low := 10, Medium := 5, High := 200;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1 elif int(this) > int(other) then -1 else 0);
end Prio;

public class Program
  public static method Main(): int
    Console.WriteLine(int(Math.Min<Prio>(Prio.Low, Prio.High)).ToString()
      + " " + int(Math.Max<Prio>(Prio.Low, Prio.High)).ToString()
      + " " + int(Math.Min<Prio>(Prio.Medium, Prio.Low)).ToString());
    return 0;
  end Main;
end Program;
