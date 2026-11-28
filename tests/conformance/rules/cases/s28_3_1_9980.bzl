//! case: s28_3_1_9980
//! doc: spec
//! section: 28.3.1
//! title: a read of a binding after a marked move inside a call operand is rejected
//! rule: the obligation has transferred out; the binding is unreadable until reassigned
//! cites: 28.3.1, 28.8.1, 15.3
//! expect: reject
//! diagnostic: moved-from
//! issue: 9716
//! notes: Harvested from the #9716 review (r43-rev-c187-9716, p45_move_member_arg_later_read). The marked
//!   move is nested in a binary operand of the outer call's argument, and the later read must still
//!   see the moved-from state.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Take(owned q: Pt): int
    return q.v;
  end Take;
  public static method Main()
    var p := new Pt(1);
    Console.WriteLine(Program.Take(move p) + 1);
    Console.WriteLine(p.v);
  end Main;
end Program;
