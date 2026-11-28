//! case: s28_3_3_9953
//! doc: spec
//! section: 28.3.3
//! title: a consume inside an interpolation hole's if-expression leaves the binding maybe-consumed
//! rule: after a K7.4 join to maybe-consumed the variable may not be read, borrowed from, or consumed,
//!   and may not flow around a loop back edge into any use, while scope-end auto-drop applies
//!   per-path
//! cites: 28.3.3, 28.3.1, 28.3, K7.4
//! expect: reject
//! diagnostic: maybe-consumed
//! issue: 9716
//! notes: Harvested from the #9716 review (r43-rev-c187-9716, p25_interp_later_read). The interpolation
//!   hole is an expression like any other; the then-arm consume joins with the else path.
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
    var b := p.v > 1;
    Console.WriteLine($"n={(if b then Program.Cnt([p]) else 0)}");
    Console.WriteLine(p.v);
  end Main;
end Program;
