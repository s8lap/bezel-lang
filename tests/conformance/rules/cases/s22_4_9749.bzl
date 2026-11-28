//! case: s22_4_9749
//! doc: spec
//! section: 22.4
//! title: after `if not TryPop(out var b) then ..; end` the recipient is readable on both paths
//! rule: an inline `out` variable counts as assigned only on control-flow paths where the
//!   introducing call was actually evaluated
//! cites: 22.4, 28.3.10
//! expect: run
//! stdout: 52450
//! notes: Harvested from the #9750 review (r43-rev-c230ff-9750, probe
//!   E02_not_failed_then_after_read_loop). The call ran on every path through the if, so b is
//!   assigned: the popped item, or null when TryPop returned false (stdlib 1 shape (a): TryPop
//!   assigns null on the false path).
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main(): int
    var acc := 0;
    using var st := new OwningStack<Pt>();
    var i := 0;
    while i < 100 do
      if i mod 2 = 0 then st.Push(new Pt(i)); end;
      if not st.TryPop(out var b) then acc += 1000; end;
      if b <> null then acc += b.v; end;
      i += 1;
    end;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
