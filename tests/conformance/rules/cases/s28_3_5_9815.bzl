//! case: s28_3_5_9815
//! doc: spec
//! section: 28.3.5
//! title: an `owned`-returning instance call feeds an `owned` instance-method parameter
//! rule: *Instance, extension, function-value invocation:* Owned.
//! cites: 28.3.5, 28.8, 28.6
//! expect: run
//! stdout: 6
//! notes: Harvested from the #9683/#9684 review (r43-rev-c167-9683, probes2/probes3). Accepting
//!   twin of s28_3_5_9814. Trace: Make() builds Widget(6); Eat returns its N, 6.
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

public class Eater2
  public method Eat(owned x: Widget): int
    using var h := move x;
    return h.N;
  end Eat;
end Eater2;

public class Program
  public static method Main(): int
    using var m := new Maker(5);
    var e := new Eater2();
    Console.WriteLine(e.Eat(m.Make()));
    return 0;
  end Main;
end Program;
