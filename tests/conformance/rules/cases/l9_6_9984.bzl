//! case: l9_6_9984
//! doc: stdlib
//! section: 9.6
//! title: assigning through a char indexer of a string array element is rejected
//! rule: public pure readonly property [i: int]: char;
//! cites: 9.6, 4.6, 23.4
//! expect: reject
//! diagnostic: read-only
//! notes: Harvested from the #9402 review (r43-rev-m174-9402, probes a2_rej / a1_twins). The stdlib String
//!   declares this member `readonly`, so it has a getter and no setter; the fixture has no other error
//!   ground. Accepting twins: l9_6_9985 (a user property of the same name with a setter), l9_6_9986 (a
//!   string-typed slot is assignable). The first `[0]` is the Array's writable indexer; only the second
//!   (the string's) is read-only.
module Conf;
import System.Collections;

public class Program
  public static method Main(): int
    var a: Array<string> := ["p"];
    a[0][0] := 'c';
    return 0;
  end Main;
end Program;
