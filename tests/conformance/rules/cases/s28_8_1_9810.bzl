//! case: s28_8_1_9810
//! doc: spec
//! section: 28.8.1
//! title: `move` of a parenthesised expression-`case` is rejected at an `owned` argument
//! rule: No other operand is admitted
//! cites: 28.8.1, 28.3, A.7
//! expect: reject
//! diagnostic: move
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). The operand of `move` is
//!   an expression-`case`, not a named binding, `owned` field or owning-collection slot,
//!   so it is not admitted (A.7 MoveExpr). Red on base: the program compiled (the review
//!   measured a use-after-free). The case spelling had no gtest row, so this row is its
//!   only pin. Accepting twin: s28_8_1_9811.
module Conf;
import System;

public class Pt
  public V: int;

  public constructor(v: int)
    this.V := v;
  end constructor;
end Pt;

public class Program
  public static method Take(owned p: Pt): int
    using var h := move p;
    return h.V;
  end Take;

  public static method Pick(c: bool): int
    var p := new Pt(8);
    var q := new Pt(9);
    return Take(move (case c of true => p, false => q));
  end Pick;

  public static method Main(): int

    return 0;
  end Main;
end Program;
