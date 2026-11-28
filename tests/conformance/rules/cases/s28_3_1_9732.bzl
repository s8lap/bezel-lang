//! case: s28_3_1_9732
//! doc: spec
//! section: 28.3.1
//! title: a TryPop recipient read after being moved behind a `not (A and TryPop)` guard is rejected
//! rule: the obligation has transferred out; the binding is unreadable until reassigned
//! cites: 28.3.1, 28.8.1, 22.4
//! expect: reject
//! diagnostic: moved
//! notes: Harvested from the #9750 review (r43-rev-c230ff-9750, probe
//!   E04_not_and_move_then_read_after_REJECT; the base accepted it). Twin: s28_3_1_9733.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Yes(): bool
    return true;
  end Yes;

  public static method Main(): int
    using var st := new OwningStack<Pt>();
    st.Push(new Pt(1));
    if not (Yes() and st.TryPop(out var b)) then return 1; end;
    using var x := move b;
    Console.WriteLine(b!.v);
    return 0;
  end Main;
end Program;
