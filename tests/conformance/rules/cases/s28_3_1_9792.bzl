//! case: s28_3_1_9792
//! doc: spec
//! section: 28.3.1
//! title: an argument reading a binding after an earlier `[move p]` literal argument consumed it is rejected
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 22.5, 15.4
//! expect: reject
//! diagnostic: moved out
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe r07_two_args_second_move).
//!   Arguments run left to right (22.5): the literal consumes p, then the second argument p.v
//!   reads it. Accepting twin: s22_5_9790 (arguments swapped).
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Two2(owned xs: OwningArray<Pt>, v: int)
    using var hold := move xs;
  end Two2;

  public static method Main(): int
    var p := new Pt(8);
    Program.Two2([move p], p.v);
    return 0;
  end Main;
end Program;
