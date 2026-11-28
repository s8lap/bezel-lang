//! case: s28_3_9871
//! doc: spec
//! section: 28.3
//! title: a lambda capturing q beside an unmarked owning literal that consumes only p is
//!   admitted
//! rule: A live closure is a live local borrow of its captures' sources (clause 5):
//! cites: 28.3.1, 28.3, 22.5
//! expect: run
//! stdout: 10
//! notes: Harvested from the #9687 (r43-rev-c178-9687) review (probes r01, r06, r08, r16, c06,
//!   b02, a01, a04, a06, a11). Admitting twin of the s28_3_986x rejections: the closure
//!   and the literal do not meet on one binding. The closure captures q while the literal
//!   consumes p. Trace: 1 element + q.v = 9, so 10. Measured on the parent of the #9687
//!   fix: green there too, a boundary row that guards against regression.
module Conf;
import System;
public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;
public class Program
  public static method FnB(f: () -> int, owned xs: OwningArray<Pt>): int
    using var hold := move xs; return hold.Count + f();
  end FnB;
  public static method Main(): int
    var p := new Pt(8);
    using var q := new Pt(9);
    Console.WriteLine(FnB(lambda() => q.v, [p]));
    return 0;
  end Main;
end Program;
