//! case: s28_3_3_9951
//! doc: spec
//! section: 28.3.3
//! title: a binding consumed in one if-expression arm inside a loop may not flow around the back edge
//! rule: after a K7.4 join to maybe-consumed the variable may not be read, borrowed from, or consumed,
//!   and may not flow around a loop back edge into any use, while scope-end auto-drop applies
//!   per-path
//! cites: 28.3.3, 28.3.1, 28.3, K7.4
//! expect: reject
//! diagnostic: maybe-consumed
//! issue: 9716
//! notes: Harvested from the #9716 review (r43-rev-c187-9716, p02_loop_backedge). The consume in the
//!   then-arm makes p maybe-consumed at the loop's back edge, and the next iteration's arm is a use
//!   of it.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Cnt(xs: owned OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count;
  end Cnt;
  public static method Main()
    var p := new Pt(1);
    for var i in 0..<3 do
      Console.WriteLine((if i = 5 then Program.Cnt([p]) else 0));
    end;
  end Main;
end Program;
