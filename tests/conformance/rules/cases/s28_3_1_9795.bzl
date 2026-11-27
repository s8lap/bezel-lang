//! case: s28_3_1_9795
//! doc: spec
//! section: 28.3.1
//! title: two distinct bindings may each be moved into one collection literal argument
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 22.3, 15.4
//! expect: run
//! stdout: 5
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe n08_two_distinct). Accepting twin
//!   of s28_3_1_9794: p and q are each consumed once. Count 2 + 3 = 5.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Two2n(owned xs: OwningArray<Pt>, v: int): int
    using var hold := move xs;
    return hold.Count + v;
  end Two2n;

  public static method Main(): int
    var p := new Pt(8);
    var q := new Pt(9);
    Console.WriteLine(Program.Two2n([move p, move q], 3));
    return 0;
  end Main;
end Program;
