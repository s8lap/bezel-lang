//! case: s28_3_1_9799
//! doc: spec
//! section: 28.3.1
//! title: a binding consumed by `[move p]` in a loop and reassigned in the same iteration stays usable
//! rule: after a K7.4 join to maybe-consumed the variable may not be read, borrowed from, or consumed, and may not flow around a loop back edge into any use
//! cites: 28.3.1, 28.3, 22.3
//! expect: run
//! stdout: 19
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe a07_loop_reassign). Accepting twin
//!   of s28_3_1_9798: every iteration reassigns p after consuming it, so the back edge carries an
//!   owned p. After 20 iterations p holds new Pt(19).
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
    var p := new Pt(0);
    var i := 0;
    while i < 20 do
      Program.Two2([move p], i);
      p := new Pt(i);
      i := i + 1;
    end while;
    Console.WriteLine(p.v);
    return 0;
  end Main;
end Program;
