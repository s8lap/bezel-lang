//! case: l5_1_9902
//! doc: stdlib
//! section: 5.1
//! title: the no-selector Min and Max over an empty Array of an enum raise
//!   InvalidOperationException
//! rule: // InvalidOperationException if empty
//! cites: 5.1
//! expect: run
//! output: min threw
//!   max threw
//! notes: Harvested from the #9443 review (r43-rev-m198-9443,
//!   probes/bis/p2_empty). Only the Array legs are kept; the empty lazy-source
//!   leg leaks (#8109). Trace: both calls raise InvalidOperationException and are
//!   caught.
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
    using var a := new Array<Rk>(0, Rk.Low);
    try
      var x := a.Min();
      Console.WriteLine("no throw " + int(x).ToString());
    catch e: InvalidOperationException =>
      Console.WriteLine("min threw");
    end;
    try
      var y := a.Max();
      Console.WriteLine("no throw " + int(y).ToString());
    catch e: InvalidOperationException =>
      Console.WriteLine("max threw");
    end;
    return 0;
  end Main;
end Program;
