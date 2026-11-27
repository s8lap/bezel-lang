//! case: s28_3_1_9752
//! doc: spec
//! section: 28.3.1
//! title: a later argument reading the consumed binding is rejected in an assignment right-hand side
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 28.3, 22.5, 15.4
//! expect: reject
//! diagnostic: already moved out
//! notes: Harvested from the #9649 review (r43-rev-c147-9649, probe x01 family, assignment spelling). Same
//!   shape as s28_3_1_9750 with the call as the right-hand side of an assignment to a declared int
//!   local rather than an initializer: `[p]` consumes `p`, the later `p.v` reads it.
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
    var r := 0;
    r := Program.Two([p], p.v);
    Console.WriteLine(r);
    return 0;
  end Main;
end Program;
