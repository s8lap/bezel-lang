//! case: s28_3_5_9810
//! doc: spec
//! section: 28.3.5
//! title: an instance call returning a plain class is a borrow and cannot feed a static `owned`
//!   parameter
//! rule: *Instance callee:* Borrow, source = the receiver.
//! cites: 28.3.5, 28.8, 28.6
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9683/#9684 review (r43-rev-c167-9683, probes2/probes3).
//!   Maker.Get() declares a plain `Widget` return (row 4, instance callee: Borrow, source
//!   = the receiver), so passing it to `owned x` hands the callee a value `m` still owns
//!   (28.8: the caller relinquishes ownership). Accepting twin: s28_3_5_9811. Red on base:
//!   the call compiled and disposed the widget twice.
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

public class Eater
  public static method Take(owned x: Widget): int
    using var h := move x;
    return h.N;
  end Take;
end Eater;

public class Program
  public static method Main(): int
    using var m := new Maker(5);
    Console.WriteLine(Eater.Take(m.Get()));
    return 0;
  end Main;
end Program;
