//! case: s28_3_1_9731
//! doc: spec
//! section: 28.3.1
//! title: a TryPop recipient moved once after `if not TryPop` is accepted (twin of s28_3_1_9730)
//! rule: the obligation has transferred out; the binding is unreadable until reassigned
//! cites: 28.3.1, 28.8.1, 22.4
//! expect: accept
//! notes: Accepting twin of s28_3_1_9730: the second move is deleted.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Run(): int
    using var st := new OwningStack<Pt>();
    st.Push(new Pt(1));
    if not st.TryPop(out var b) then return 1; end;
    using var x := move b;
    return 0;
  end Run;
end Program;
