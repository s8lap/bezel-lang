//! case: s28_6_9796
//! doc: spec
//! section: 28.6
//! title: a plain-class instance call result stored into an owning inline-array slot is rejected
//! rule: A **borrow** stored into an owned location — an `owned` field, an owning-collection slot, or an owned-state binding
//! cites: 28.6, 28.3.5, 15.1.1
//! expect: reject
//! diagnostic: borrow cannot be stored
//! notes: Harvested from the #9550 review (r43-rev-c161-9550, probe r01_instance_L). The owning-
//!   collection-slot spelling of s28_6_9790: `[2 owned]Widget?` slots are owned locations.
//!   Accepting twin: s28_3_5_9796 (compile-only; the leak of the accepting spelling is #9694, so
//!   it is not a run case).
module Conf;

public class Widget
  public N: int;

  public constructor(n: int)
    this.N := n;
  end constructor;
end Widget;

public class Maker
  private owned w: Widget;

  public constructor(n: int)
    this.w := new Widget(n);
  end constructor;

  public method Get(): Widget => this.w;

  public method Alt(): Widget => this.w;

  public method Make(): owned Widget => new Widget(this.w.N + 1);
end Maker;

public class Program
  public static method Main(): int
    using var m := new Maker(5);
    var a: [2 owned]Widget? := [null, null];
    a[0] := m.Get();
    Console.WriteLine(1);
    return 0;
  end Main;
end Program;
