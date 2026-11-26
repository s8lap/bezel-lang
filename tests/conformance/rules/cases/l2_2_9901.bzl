//! case: l2_2_9901
//! doc: stdlib
//! section: 2.2
//! title: Math.Clamp over an enum that declares CompareTo clamps by that
//!   CompareTo, not by ordinal
//! rule: `Clamp(value, low, high)` returns `low` when `value` compares less
//!   than `low`, `high` when it compares greater than `high`, and `value`
//!   otherwise
//! cites: 2.2, 2.8
//! expect: run
//! stdout: 0 0 0
//! notes: Harvested from the #9443 review (r43-rev-m198-9443,
//!   probes/bis/only3). Trace, ranks Medium 0, Low 1, High 2: Clamp(Medium, Low,
//!   High): Medium < Low, so low = Low (0); Clamp(High, Medium, Low): low <= high
//!   holds (0 <= 1), High > Low, so high = Low (0); Clamp(Low, Medium, High):
//!   within range, so value = Low (0). The ordinal order would print 1 0 1.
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
    Console.WriteLine(int(Math.Clamp<Rk>(Rk.Medium, Rk.Low, Rk.High)).ToString()
      + " " + int(Math.Clamp<Rk>(Rk.High, Rk.Medium, Rk.Low)).ToString()
      + " " + int(Math.Clamp<Rk>(Rk.Low, Rk.Medium, Rk.High)).ToString());
    return 0;
  end Main;
end Program;
