//! case: s22_4_9735
//! doc: spec
//! section: 22.4
//! title: a TryPop recipient behind an `and` guard that skipped the call is not read after the if
//! rule: an inline `out` variable counts as assigned only on control-flow paths where the
//!   introducing call was actually evaluated
//! cites: 22.4, 28.3.10
//! expect: run
//! stdout: 2500
//! notes: Harvested from the #9798 review (r43-rev-c230ff-9750, probe N16_and_skipped_loop). The
//!   recipient is read only inside the then arm, where the call ran. On the skipped path it
//!   stays unassigned and unread.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main(): int
    var sum := 0;
    using var st := new OwningStack<Pt>();
    var i := 0;
    while i < 100 do
      st.Push(new Pt(i));
      if i mod 2 = 1 and st.TryPop(out var b) then sum += b!.v; end;
      i += 1;
    end;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
