//! case: s28_3_5_9795
//! doc: spec
//! section: 28.3.5
//! title: a conditional of an `owned` call and a `new` stored into an `owned` field is accepted
//! rule: *Instance, extension, function-value invocation:* Owned.
//! cites: 28.3.5, 28.6, 20
//! expect: run
//! stdout: 6
//! notes: Harvested from the #9550 review (r43-rev-c161-9550, probe a27_cond_owned_owned_F). Accepting
//!   twin of s28_6_9795: the declared return is `owned`, so the call is an owned production (row
//!   1) and 28.6 admits it into an owned field. Base-green admit row.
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

public class Holder
  private owned r: Widget;

  public constructor(m: Maker, c: bool)
    this.r := (if c then m.Make() else new Widget(3));
  end constructor;

  public method Val(): int => this.r.N;
end Holder;

public class Program
  public static method Main(): int
    using var m := new Maker(5);
    using var h := new Holder(m, true);
    Console.WriteLine(h.Val());
    return 0;
  end Main;
end Program;
