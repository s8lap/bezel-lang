//! case: s28_3_1_9733
//! doc: spec
//! section: 28.3.1
//! title: a TryPop recipient read before being moved behind a `not (A and TryPop)` guard is accepted
//! rule: the obligation has transferred out; the binding is unreadable until reassigned
//! cites: 28.3.1, 28.8.1, 22.4
//! expect: accept
//! notes: Accepting twin of s28_3_1_9732: the read comes before the move.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Yes(): bool
    return true;
  end Yes;

  public static method Run(): int
    using var st := new OwningStack<Pt>();
    st.Push(new Pt(1));
    if not (Yes() and st.TryPop(out var b)) then return 1; end;
    Console.WriteLine(b!.v);
    using var x := move b;
    return 0;
  end Run;
end Program;
