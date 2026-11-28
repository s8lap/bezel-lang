//! case: s28_11_9870
//! doc: spec
//! section: 28.11
//! title: move of a local bound from PopAt, which takes the element out, is admitted and the
//!   value is used
//! rule: The `PopAt` family of methods covers the common case where the user wants to take an
//!   element out and let the collection close the gap;
//! cites: 28.11, 28.3.7
//! expect: run
//! stdout: 2
//! notes: Harvested from the #9701 (r43-rev-c180-9701) review (corpus-candidates s28_3_7_*,
//!   s28_11_*, s28_8_1_*). Admitting twin of the rejections: PopAt hands the caller an
//!   owned value, so b holds an owned value and move b transfers it. Trace: z is Pt(1), xs
//!   has one element left, 1 + 1 = 2. Measured on the parent of the #9701 fix: green there
//!   too, a boundary row that guards against regression.
module Conf;
import System;
public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;
public class Program
  public static method Main(): int
    using var xs: OwningArray<Pt> := [new Pt(1), new Pt(2)];
    var b := xs.PopAt(0);
    var y := move b;
    using var z := move y;
    Console.WriteLine(z.v + xs.Count);
    return 0;
  end Main;
end Program;
