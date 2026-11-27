//! case: s28_3_5_9814
//! doc: spec
//! section: 28.3.5
//! title: a plain-class instance call result cannot feed an `owned` instance-method parameter
//! rule: *Instance callee:* Borrow, source = the receiver.
//! cites: 28.3.5, 28.8, 28.6
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9683/#9684 review (r43-rev-c167-9683, probes2/probes3). Same rule
//!   as s28_3_5_9810 at an instance method's `owned` parameter (third owned-argument
//!   sink). Accepting twin: s28_3_5_9815.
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
    Console.WriteLine(e.Eat(m.Get()));
    return 0;
  end Main;
end Program;
