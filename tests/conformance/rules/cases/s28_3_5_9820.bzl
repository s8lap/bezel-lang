//! case: s28_3_5_9820
//! doc: spec
//! section: 28.3.5
//! title: a function value returning a plain class yields a borrow, not an `owned` argument
//! rule: *Function-value invocation:* Borrow, sources = the function value's source set
//! cites: 28.3.5, 28.8, 28.6, 27.7
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9683/#9684 review (r43-rev-c167-9683, probes2/probes3). Row 4,
//!   function-value invocation: sources are the function value's source set (here `m`).
//!   Accepting twin: s28_3_5_9821.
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
    var f: () -> Widget := m.Get;
    Console.WriteLine(Eater.Take(f()));
    return 0;
  end Main;
end Program;
