//! case: s28_3_10_9501
//! doc: spec
//! section: 28.3.10
//! title: move out of a plain var owned local into an owned parameter is accepted
//! rule: declare it `using var` (scope-bound disposal — the value may not then be moved out)
//! cites: 28.3.10, 28.10, 28.8
//! expect: run
//! output: 1
//! notes: Accepting twin of s28_3_10_9500 (harvested from the #9827 review, probe r20): the same program with
//!   a plain `var u`, whose obligation `move u` transfers into the owned parameter.
module Conf;

public class Widget
  public constructor() end constructor;
  public method Ping(): int
    return 1;
  end Ping;
end Widget;

public class Program
  public static method Take(owned w: Widget): int
    return w.Ping();
  end Take;

  public static method Main(): int
    var u := new Widget();
    var n := Take(move u);
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
