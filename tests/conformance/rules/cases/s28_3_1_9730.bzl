//! case: s28_3_1_9730
//! doc: spec
//! section: 28.3.1
//! title: a TryPop recipient moved twice after `if not TryPop` is rejected as already moved
//! rule: the obligation has transferred out; the binding is unreadable until reassigned
//! cites: 28.3.1, 28.8.1, 22.4
//! expect: reject
//! diagnostic: moved
//! notes: Harvested from the #9750 review (r43-rev-c230ff-9750, probe
//!   E05_not_guard_move_twice_REJECT; the base accepted it and the second move was a
//!   use-after-free). The recipient is an owned local after the negated guard. Twin:
//!   s28_3_1_9731.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main(): int
    using var st := new OwningStack<Pt>();
    st.Push(new Pt(1));
    if not st.TryPop(out var b) then return 1; end;
    using var x := move b;
    using var y := move b;
    return 0;
  end Main;
end Program;
