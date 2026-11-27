//! case: s28_3_5_9812
//! doc: spec
//! section: 28.3.5
//! title: a plain-class instance call result cannot feed an `owned` constructor parameter
//! rule: *Instance callee:* Borrow, source = the receiver.
//! cites: 28.3.5, 28.8, 28.6
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9683/#9684 review (r43-rev-c167-9683, probes2/probes3). Same rule
//!   as s28_3_5_9810 at a constructor `owned` parameter (a second owned-argument sink).
//!   Accepting twin: s28_3_5_9813.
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
    using var h := new Holder(m.Get());
    Console.WriteLine(h.Val());
    return 0;
  end Main;
end Program;
