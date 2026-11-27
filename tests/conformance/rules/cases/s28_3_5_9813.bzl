//! case: s28_3_5_9813
//! doc: spec
//! section: 28.3.5
//! title: an `owned`-returning instance call feeds an `owned` constructor parameter
//! rule: *Instance, extension, function-value invocation:* Owned.
//! cites: 28.3.5, 28.8, 28.6
//! expect: run
//! stdout: 6
//! notes: Harvested from the #9683/#9684 review (r43-rev-c167-9683, probes2/probes3). Accepting
//!   twin of s28_3_5_9812. Trace: Make() builds Widget(6); Holder stores it; Val() is 6.
module Conf;
import System;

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

  public method Make(): owned Widget => new Widget(this.w.N + 1);
end Maker;

public class Holder
  private owned r: Widget;

  public constructor(owned x: Widget)
    this.r := x;
  end constructor;

  public method Val(): int => this.r.N;
end Holder;

public class Program
  public static method Main(): int
    using var m := new Maker(5);
    using var h := new Holder(m.Make());
    Console.WriteLine(h.Val());
    return 0;
  end Main;
end Program;
