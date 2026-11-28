//! case: s28_3_10_9500
//! doc: spec
//! section: 28.3.10
//! title: move out of a using var local is rejected
//! rule: declare it `using var` (scope-bound disposal — the value may not then be moved out)
//! cites: 28.3.10, 28.10, 28.8
//! expect: reject
//! diagnostic: cannot move out of `using var`
//! notes: Harvested from the #9827 review (r43-rev-c263-9827, probe r20, simplified to a plain class so the
//!   only ground is the move). `using var u` is scope-bound, so its value may not be moved into the owned
//!   parameter; accepting twin s28_3_10_9501 uses a plain var, which can be moved.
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
    using var u := new Widget();
    var n := Take(move u);
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
