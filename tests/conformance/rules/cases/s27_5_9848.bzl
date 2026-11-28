//! case: s27_5_9848
//! doc: spec
//! section: 27.5
//! title: a constructor string parameter extended in the body and captured per construction is
//!   fresh per call
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 22.7
//! expect: run
//! stdout: 1090
//! notes: Harvested from the #9702 (r43-rev-c176-9702) review (probes q1, q1c, q2, q3, q7, q9,
//!   q11). Each construction is a new activation with its own parameter s, which the body
//!   writes once and the closure then reads (27.5). Trace: the chain sums len("zz" + j +
//!   "w") = 3 + digits(j) over j = 0..199, with digits 1 for 10 values, 2 for 90, 3 for
//!   100 = 490; 600 + 490 = 1090. Measured on the parent of the #9702 fix: green there
//!   too, a boundary row that guards against regression.
module Conf;
import System;
public class Hd
  public G: () -> int := lambda() => 0;
end Hd;
record R
  public V: int;
  public constructor(s: string, h: Hd)
    s := s + "w";
    var prev := h.G;
    h.G := lambda(): int => prev() + s.Length;
    this.V := 0;
  end constructor;
end R;
public class Program
  public static method Main(): int
    var hd := new Hd();
    for var j in 0 ..< 200 do
      var r := new R("zz" + j.ToString(), hd);
    end for;
    Console.WriteLine($"{hd.G()}");
    return 0;
  end Main;
end Program;
