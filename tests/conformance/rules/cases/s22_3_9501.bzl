//! case: s22_3_9501
//! doc: spec
//! section: 22.3
//! title: an unmarked argument at a non-owned parameter position is accepted
//! rule: writing it on a borrow, a fresh producer, or a non-`owned` parameter position is likewise an error
//! cites: 22.3, 28.8
//! expect: run
//! output: 1
//! notes: Accepting twin of s22_3_9500 (harvested from the #9827 review, r43-rev-c263-9827, probe r01): the
//!   same program with the `move` marker dropped, which is what a borrow slot takes.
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
    var n := Use(q);
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
