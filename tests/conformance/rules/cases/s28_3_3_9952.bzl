//! case: s28_3_3_9952
//! doc: spec
//! section: 28.3.3
//! title: a binding consumed again after a one-arm consume is rejected as maybe-consumed
//! rule: after a K7.4 join to maybe-consumed the variable may not be read, borrowed from, or consumed,
//!   and may not flow around a loop back edge into any use, while scope-end auto-drop applies
//!   per-path
//! cites: 28.3.3, 28.3.1, 28.3, K7.4
//! expect: reject
//! diagnostic: maybe-consumed
//! issue: 9716
//! notes: Harvested from the #9716 review (r43-rev-c187-9716, p18_consume_after_maybe). The second store
//!   consumes a maybe-consumed binding, which the sentence bars alongside reading and borrowing.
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
    var p := new Pt(1);
    var b := p.v > 0;
    Console.WriteLine((if b then Program.Cnt([p]) else 0));
    Console.WriteLine(Program.Cnt([p]));
  end Main;
end Program;
