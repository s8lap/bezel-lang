//! case: l5_1_9900
//! doc: stdlib
//! section: 5.1
//! title: the no-selector Min and Max over an Array of an enum that declares
//!   CompareTo follow that CompareTo
//! rule: `Min` and `Max` without a selector are generic over comparable types:
//! cites: 5.1, 2.8
//! expect: run
//! stdout: 1 2
//! notes: Harvested from the #9443 review (r43-rev-m198-9443,
//!   probes/bis/p1_matrix). Trace, ranks Medium 0, Low 1, High 2, over [Low,
//!   Medium, High]: Min = Medium (1), Max = High (2). The ordinal order would
//!   print 0 2.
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
    using var a := new Array<Rk>(3, Rk.Low);
    a[0] := Rk.Low;
    a[1] := Rk.Medium;
    a[2] := Rk.High;
    Console.WriteLine(int(a.Min()).ToString() + " " + int(a.Max()).ToString());
    return 0;
  end Main;
end Program;
