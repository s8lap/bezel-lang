//! case: s28_3_7_9537
//! doc: spec
//! section: 28.3.7
//! title: move of the recipient of OwningStack.TryPop's out owned argument is admitted
//! rule: `TryPeek` leaves where `TryPop`/`TryDequeue` remove
//! cites: 28.3.7, 22.6, 22.3
//! expect: run
//! stdout: 3
//! issue: 9734
//! notes: Harvested from the #9734 review (r43-rev-c198-9734, probe l4_move_then_tryget_owned, reshaped to `out var`; base-green accepting twin of the
//!   TryGetValue rejects). TryPop removes the element and declares `out owned`, so `out var b` adopts an owned local that `move b` hands to y. Prints y.v = 3.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var sum := 0;
    using var s := new OwningStack<Pt>();
    s.Push(new Pt(3));
    if s.TryPop(out var b) then
      using var y := move b;
      sum += y!.v;
    end;
    Console.WriteLine(sum);
  end Main;
end Program;
