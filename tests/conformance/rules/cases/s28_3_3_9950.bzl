//! case: s28_3_3_9950
//! doc: spec
//! section: 28.3.3
//! title: a binding consumed on the right of ?? is maybe-consumed and may not be read afterwards
//! rule: after a K7.4 join to maybe-consumed the variable may not be read, borrowed from, or consumed,
//!   and may not flow around a loop back edge into any use, while scope-end auto-drop applies
//!   per-path
//! cites: 28.3.3, 28.3.1, 28.3, K7.4
//! expect: reject
//! diagnostic: maybe-consumed
//! issue: 9716
//! notes: Harvested from the #9716 review (r43-rev-c187-9716, p04_nullcoal_later_read). The right operand
//!   of ?? runs only when ni is null, so the marker-free literal store (K3.1) consumes p on one path
//!   only; the K7.4 join leaves p maybe-consumed and the later p.v is a read. Dropping the last line
//!   gives the accepting twin, disposed per path.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Cnt(owned xs: OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count;
  end Cnt;
  public static method Main()
    var p := new Pt(3);
    var ni: int? := 5;
    Console.WriteLine(ni ?? Program.Cnt([p]));
    Console.WriteLine(p.v);
  end Main;
end Program;
