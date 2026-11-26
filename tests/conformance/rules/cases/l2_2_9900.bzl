//! case: l2_2_9900
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Math.Max over an enum that declares CompareTo order by
//!   that CompareTo, not by ordinal
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 2.2, 2.8
//! expect: run
//! stdout: 1 0 2
//! notes: Harvested from the #9443 review (r43-rev-m198-9443,
//!   probes/bis/only2). Trace, with ranks Medium 0, Low 1, High 2: Min(Low,
//!   Medium): Low.CompareTo(Medium) = 1 > 0, so b, Medium (index 1); Max(Low,
//!   Medium): 1 >= 0, so a, Low (0); Max(High, Medium): 2 >= 0, so a, High (2).
//!   The ordinal order would print 0 1 2.
module Conf;

import System;

// The order of Rk is Medium < Low < High, unrelated to the declaration order.
public enum Rk: IComparable<Rk>
  Low, Medium, High;
  public method CompareTo(other: Rk): int
    var a := (if this = Rk.Medium then 0 elif this = Rk.Low then 1 else 2);
    var b := (if other = Rk.Medium then 0 elif other = Rk.Low then 1 else 2);
    return a - b;
  end CompareTo;
end Rk;

public class Program
  public static method Main(): int
    Console.WriteLine(int(Math.Min<Rk>(Rk.Low, Rk.Medium)).ToString()
      + " " + int(Math.Max<Rk>(Rk.Low, Rk.Medium)).ToString()
      + " " + int(Math.Max<Rk>(Rk.High, Rk.Medium)).ToString());
    return 0;
  end Main;
end Program;
