//! case: s28_3_9875
//! doc: spec
//! section: 28.3
//! title: move of an owned local into an owning literal element is admitted
//! rule: store into an `owned` field or owning-collection slot, including through a
//!   `set(owned)` accessor
//! cites: 28.3.1, 28.3.7
//! expect: run
//! stdout: 6
//! notes: Harvested from the #9701 (r43-rev-c180-9701) review (corpus-candidates s28_3_7_*,
//!   s28_11_*, s28_8_1_*). Admitting twin: f is an owned local, so the marked transfer
//!   into the literal slot is the sanctioned one. Trace: l[0].v = 5 and l.Count = 1, so 6.
//!   Measured on the parent of the #9701 fix: green there too, a boundary row that guards
//!   against regression.
module Conf;
import System;
public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;
public class Program
  public static method Main(): int
    var f := new Pt(5);
    using var l: OwningArray<Pt> := [move f];
    Console.WriteLine(l[0].v + l.Count);
    return 0;
  end Main;
end Program;
