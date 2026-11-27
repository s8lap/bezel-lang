//! case: s28_8_1_9815
//! doc: spec
//! section: 28.8.1
//! title: `move` of a `??` expression is rejected at an `owned` argument
//! rule: No other operand is admitted
//! cites: 28.8.1, 28.3, A.7
//! expect: reject
//! diagnostic: move
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). A `??` operand of `move`
//!   is not a named binding. Accepting twin: s28_8_1_9816, which spells the remedy the A.7
//!   note gives (mark the branches of an if-expression).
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
    var n: Pt? := null;
    var p := new Pt(8);
    return Take(move (n ?? p));
  end Pick;

  public static method Main(): int

    return 0;
  end Main;
end Program;
