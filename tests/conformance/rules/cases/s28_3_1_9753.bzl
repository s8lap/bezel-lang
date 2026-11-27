//! case: s28_3_1_9753
//! doc: spec
//! section: 28.3.1
//! title: a later argument reading the second element of a consuming literal is rejected
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 28.3, 22.5, 15.4
//! expect: reject
//! diagnostic: already moved out
//! notes: Harvested from the #9649 review (r43-rev-c147-9649, probe c02_two_elems). The literal `[p, q]`
//!   consumes both named owned locals; the later argument reads `q`, the SECOND element, so the
//!   rejection is not limited to the first element. Distinct locals p and q are both consumed.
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
    var q := new Pt(9);
    var r := Program.Two([p, q], q.v);
    Console.WriteLine(r);
    return 0;
  end Main;
end Program;
