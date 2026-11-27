//! case: s28_3_1_9750
//! doc: spec
//! section: 28.3.1
//! title: a later argument reading the binding an owning-literal argument consumed is rejected (initializer)
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 28.3, 22.5, 15.4
//! expect: reject
//! diagnostic: already moved out
//! notes: Harvested from the #9649 review (r43-rev-c147-9649, probe a01_issue_call). The literal `[p]` at
//!   the owned parameter consumes `p` (K3.1: a store into an owning-collection slot), and arguments
//!   run left to right (22.5), so `p.v` is a read of a moved-from binding. Same program as the
//!   accepting twin s22_5_9720 with the two arguments swapped; the call sits in a local initializer.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Two(xs: owned OwningArray<Pt>, v: int): int
    using var hold := move xs;
    return hold.Count + v;
  end Two;

  public static method Main(): int
    var p := new Pt(8);
    var r := Program.Two([p], p.v);
    Console.WriteLine(r);
    return 0;
  end Main;
end Program;
