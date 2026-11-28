//! case: s28_3_9867
//! doc: spec
//! section: 28.3
//! title: move of a borrow local rebound in a loop from element reads is rejected
//! rule: `b` is a borrow; there is nothing to transfer
//! cites: 28.3.7, 28.3.4, 28.8.1
//! expect: reject
//! diagnostic: `move` is not admitted on a borrow
//! notes: Harvested from the #9701 (r43-rev-c180-9701) review (corpus-candidates s28_3_7_*,
//!   s28_11_*, s28_8_1_*). An indexer read of an owning-family collection is a borrowed
//!   producer (28.3 producers table), so b is a borrow and `move b` has nothing to
//!   transfer (28.3.7). Every assignment to b in the loop is another element read, so b
//!   stays a borrow. Measured on the parent of the #9701 fix: this row is red there (the
//!   base accepts the program (compiles with exit 0)) and green on the tip.
module Conf;
import System;
public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;
public class Program
  public static method Main(): int
    using var xs: OwningArray<Pt> := [new Pt(1), new Pt(2)];
    var b := xs[0];
    var i := 0;
    while i < 2 do b := xs[i]; i += 1; end;
    var y := move b;
    return 0;
  end Main;
end Program;
