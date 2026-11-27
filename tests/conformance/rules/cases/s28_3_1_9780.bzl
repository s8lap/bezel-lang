//! case: s28_3_1_9780
//! doc: spec
//! section: 28.3.1
//! title: a later argument reading a binding consumed by a literal in a nested earlier call is rejected
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 28.3, 22.5, 15.4
//! expect: reject
//! diagnostic: already moved out
//! notes: Harvested from the #9669 review (r43-rev-c158-9669, probe h_reject_nested_literal_later_arg).
//!   The literal [p] is the argument of Wrap, itself the first argument of Two, so the literal
//!   sits one call deeper than the s28_3_1_9750 shape. Arguments run left to right (22.5):
//!   Wrap([p]) is evaluated in full first, consuming p (K3.1: a store into an owning-collection
//!   slot), and the later p.v reads a moved-from binding. Accepting twin: s22_5_9780 (arguments
//!   swapped). Base accepts this program and the binary faults, so the verdict differs on base.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Wrap(owned xs: OwningArray<Pt>): owned OwningArray<Pt>
    return xs;
  end Wrap;

  public static method Two(owned xs: OwningArray<Pt>, v: int): int
    using var hold := move xs;
    return hold.Count + v;
  end Two;

  public static method Main(): int
    var p := new Pt(8);
    var r := Program.Two(Program.Wrap([p]), p.v);
    Console.WriteLine(r);
    return 0;
  end Main;
end Program;
