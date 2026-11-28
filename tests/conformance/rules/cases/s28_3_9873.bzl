//! case: s28_3_9873
//! doc: spec
//! section: 28.3
//! title: a lambda capturing p beside a borrowing-family array literal containing p is admitted
//! rule: A live closure is a live local borrow of its captures' sources (clause 5):
//! cites: 28.3.1, 28.3, 22.5
//! expect: run
//! stdout: 9
//! notes: Harvested from the #9687 (r43-rev-c178-9687) review (probes r01, r06, r08, r16, c06,
//!   b02, a01, a04, a06, a11). Admitting twin of the s28_3_986x rejections: the closure
//!   and the literal do not meet on one binding. An Array<Pt> literal lends and does not
//!   own its elements, so p is not consumed. Trace: 1 + 8 = 9. Measured on the parent of
//!   the #9687 fix: green there too, a boundary row that guards against regression.
module Conf;
import System;
public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;
public class Program
  public static method FnBorrowArr(f: () -> int, xs: Array<Pt>): int
    return xs.Count + f();
  end FnBorrowArr;
  public static method Main(): int
    using var p := new Pt(8);
    Console.WriteLine(FnBorrowArr(lambda() => p.v, [p]));
    return 0;
  end Main;
end Program;
