//! case: s28_3_5_9819
//! doc: spec
//! section: 28.3.5
//! title: an `owned`-returning extension call feeds an `owned` parameter
//! rule: *Instance, extension, function-value invocation:* Owned.
//! cites: 28.3.5, 28.8, 28.6, 26.7
//! expect: run
//! stdout: 6
//! notes: Harvested from the #9683/#9684 review (r43-rev-c167-9683, probes2/probes3). Accepting
//!   twin of s28_3_5_9818. Trace: Get().N is 5; MakeX builds Widget(5 + 1); Take returns
//!   6.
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

public extension Maker
  public method PeekX(): Widget => this.Get();

  public method MakeX(): owned Widget => new Widget(this.Get().N + 1);
end extension;

public class Eater
  public static method Take(owned x: Widget): int
    using var h := move x;
    return h.N;
  end Take;
end Eater;

public class Program
  public static method Main(): int
    using var m := new Maker(5);
    Console.WriteLine(Eater.Take(m.MakeX()));
    return 0;
  end Main;
end Program;
