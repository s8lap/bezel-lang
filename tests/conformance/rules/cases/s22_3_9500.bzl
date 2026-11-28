//! case: s22_3_9500
//! doc: spec
//! section: 22.3
//! title: move at a non-owned parameter position is rejected
//! rule: writing it on a borrow, a fresh producer, or a non-`owned` parameter position is likewise an error
//! cites: 22.3, 28.8
//! expect: reject
//! diagnostic: only valid on an argument to an `owned` parameter
//! notes: Harvested from the #9827 review (r43-rev-c263-9827, probe r01, adapted from an IEnumerable formal to
//!   a plain class formal so the only ground is the marker). Use takes a plain (borrowing) parameter, so
//!   `move q` at it is the error; accepting twin s22_3_9501 differs by dropping the marker. Widget is
//!   trivial-dispose, so the plain var carries no must-use warning.
module Conf;

public class Widget
  public constructor() end constructor;
  public method Ping(): int
    return 1;
  end Ping;
end Widget;

public class Program
  public static method Use(w: Widget): int
    return w.Ping();
  end Use;

  public static method Main(): int
    var q := new Widget();
    var n := Use(move q);
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
