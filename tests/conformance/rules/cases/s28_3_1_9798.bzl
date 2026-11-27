//! case: s28_3_1_9798
//! doc: spec
//! section: 28.3.1
//! title: a `[move p]` literal element in a loop body that never reassigns p is rejected
//! rule: after a K7.4 join to maybe-consumed the variable may not be read, borrowed from, or consumed, and may not flow around a loop back edge into any use
//! cites: 28.3.1, 28.3, 22.3
//! expect: reject
//! diagnostic: consume
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe r06_loop_nonreassign). p is moved-
//!   from at the end of the first iteration and flows around the loop back edge into the next
//!   iteration's `move p`. Accepting twin: s28_3_1_9799 (reassigned inside the loop).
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
    var i := 0;
    while i < 2 do
      Program.Two2([move p], i);
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
