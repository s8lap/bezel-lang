//! case: s28_3_5_9796
//! doc: spec
//! section: 28.3.5
//! title: an `owned`-returning instance call stored into an owning inline-array slot is accepted
//! rule: *Instance, extension, function-value invocation:* Owned.
//! cites: 28.3.5, 28.6, 15.1.1
//! expect: accept
//! notes: Harvested from the #9550 review (r43-rev-c161-9550, probe a01_owned_instance_L). Accepting
//!   twin of s28_6_9796 and compile-only (accept): the run spelling leaks (#9694), so it is not
//!   harvested as a run case.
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

public class Filler
  public static method Fill(m: Maker)
    var a: [2 owned]Widget? := [null, null];
    a[0] := m.Make();
  end Fill;
end Filler;
