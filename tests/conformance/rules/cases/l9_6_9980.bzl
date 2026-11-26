//! case: l9_6_9980
//! doc: stdlib
//! section: 9.6
//! title: assigning to a string's read-only IsAscii is rejected
//! rule: public pure readonly property IsAscii: bool;
//! cites: 9.6, 23.3
//! expect: reject
//! diagnostic: read-only
//! notes: Harvested from the #9402 review (r43-rev-m174-9402, probes a2_rej / a1_twins). The stdlib String
//!   declares this member `readonly`, so it has a getter and no setter; the fixture has no other error
//!   ground. Accepting twins: l9_6_9985 (a user property of the same name with a setter), l9_6_9986 (a
//!   string-typed slot is assignable).
module Conf;

public class Program
  public static method Main(): int
    var s: string := "abc";
    s.IsAscii := false;
    return 0;
  end Main;
end Program;
