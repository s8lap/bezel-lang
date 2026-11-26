//! case: l2_2_9903
//! doc: stdlib
//! section: 2.2
//! title: generic wrappers over T: IComparable<T> bound to an enum order by the
//!   enum's CompareTo
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 2.2, 2.8, 14.2
//! expect: run
//! stdout: 1 0 0
//! notes: Harvested from the #9443 review (r43-rev-m198-9443,
//!   probes/bis/only4). Trace, ranks Medium 0, Low 1, High 2: Smaller(Low,
//!   Medium) = Medium (1); Bigger(Low, Medium) = Low (0); Clamped(Medium, Low,
//!   High) = Low (0).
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
  public static method Smaller<T>(a: T, b: T): T where T: IComparable<T>
    return Math.Min<T>(a, b);
  end Smaller;

  public static method Bigger<T>(a: T, b: T): T where T: IComparable<T>
    return Math.Max<T>(a, b);
  end Bigger;

  public static method Clamped<T>(v: T, l: T, h: T): T where T: IComparable<T>
    return Math.Clamp<T>(v, l, h);
  end Clamped;

  public static method Main(): int
    Console.WriteLine(int(Smaller<Rk>(Rk.Low, Rk.Medium)).ToString()
      + " " + int(Bigger<Rk>(Rk.Low, Rk.Medium)).ToString()
      + " " + int(Clamped<Rk>(Rk.Medium, Rk.Low, Rk.High)).ToString());
    return 0;
  end Main;
end Program;
