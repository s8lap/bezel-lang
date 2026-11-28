//! case: s28_3_3_9954
//! doc: spec
//! section: 28.3.3
//! title: a binding consumed on both arms of an if-expression may be reassigned and read
//! rule: A **moved-from** LHS is an owned-state LHS holding no live value: it requires an owned RHS and
//!   displaces nothing
//! cites: 28.3.3, 28.3.1, 28.3
//! expect: run
//! output: 1
//!   1
//!   1
//!   2
//!   1
//!   3
//!   3
//!   4
//!   8
//! issue: 9716
//! notes: Harvested from the #9716 review (r43-rev-c187-9716, p34_both_arms_then_reassign). Both arms kill
//!   p, so after the join p is moved-from; the reassignment displaces nothing and leaves it owned and
//!   readable. Even i: Cnt returns 1; odd i: Take returns i. Then p.v reads i + 1. Each iteration
//!   builds two Pt, so Freed is 8.
module Conf;

public class Pt
  public static Freed: int := 0;
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
  destructor Pt.Freed := Pt.Freed + 1; end destructor;
end Pt;

public class Program
  public static method Cnt(xs: owned OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count;
  end Cnt;
  public static method Take(owned q: Pt): int
    return q.v;
  end Take;
  public static method Main()
    for var i in 0..<4 do
      var p := new Pt(i);
      var b := i mod 2 = 0;
      Console.WriteLine((if b then Program.Cnt([p]) else Program.Take(move p)));
      p := new Pt(i + 1);
      Console.WriteLine(p.v);
    end;
    Console.WriteLine(Pt.Freed);
  end Main;
end Program;
