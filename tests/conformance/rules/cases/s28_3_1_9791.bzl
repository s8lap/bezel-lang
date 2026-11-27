//! case: s28_3_1_9791
//! doc: spec
//! section: 28.3.1
//! title: a binding consumed by a `[move p]` literal element is readable again once reassigned
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 22.3, 15.4
//! expect: run
//! stdout: 9
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe a06_reassign_after). Accepting
//!   twin of s28_3_1_9790: the same call, then `p := new Pt(9)` ends the moved-from state, so the
//!   read prints the new value 9.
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
    Program.Two2([move p], 3);
    p := new Pt(9);
    Console.WriteLine(p.v);
    return 0;
  end Main;
end Program;
