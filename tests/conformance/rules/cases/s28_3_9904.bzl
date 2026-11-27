//! case: s28_3_9904
//! doc: spec
//! section: 28.3
//! title: an owned local placed in an owning-array literal that is a call argument is consumed by the literal
//! rule: the read transfers ownership out of `x` and `x` takes the
//! cites: 28.3, 28.3.4, 28.11
//! expect: run
//! stdout: 1
//! notes: Harvested from the #9579 review (r43-rev-c129-9579-ff, p01_issue_literal_repro). The literal `[p]` is
//!   an owned-consuming position for the owned local `p`; the owning array is passed to the `owned`
//!   formal, which disposes it and its element exactly once. Take returns the Count of the array, 1.
//!   Accepting twin of s28_3_9906 and s28_3_9907.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Take(x: owned OwningArray<Pt>): int
    using var hold := move x;
    return hold.Count;
  end Take;

  public static method Main(): int
    var p := new Pt(1);
    Console.WriteLine(Program.Take([p]));
    return 0;
  end Main;
end Program;
