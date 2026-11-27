//! case: s28_3_9906
//! doc: spec
//! section: 28.3
//! title: a read of an owned local after a literal in a call argument consumed it is rejected
//! rule: a later read is an error until reassigned
//! cites: 28.3, 28.3.4, 28.3.1
//! expect: reject
//! diagnostic: already moved out
//! notes: Harvested from the #9579 review (r43-rev-c129-9579-ff, t07_two3_then_read). The literal `[p]`
//!   consumes `p` (28.3.4), leaving it moved-from, and `p.v` on the next statement is a read of it. The
//!   only difference from the accepting twin s28_3_9905 is that second read.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Two3(n: int, x: owned OwningArray<Pt>): int
    using var h := move x;
    return h.Count + n;
  end Two3;

  public static method Main(): int
    var p := new Pt(1);
    Console.WriteLine(Program.Two3(p.v, [p]));
    Console.WriteLine(p.v);
    return 0;
  end Main;
end Program;
