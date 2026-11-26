//! case: s9_5_9903
//! doc: spec
//! section: 9.5
//! title: a with copy of a Range over long replaces End and Step, and over uint replaces End
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged
//! cites: 16.3
//! expect: run
//! output: 9 -1 1
//!   4000000000 5
//! notes: Harvested from the #9473 review (r43-rev-m193-9473, probe e_long). Range<T> is a record (stdlib 9.8:
//!   Start, End, Step, IsEndInclusive).
module Conf;

import System;

public class Program
  public static method Main(): int
    var r: Range<long> := 1L..5L;
    var s := r with(End := 9L, Step := -1L);
    Console.WriteLine($"{s.End} {s.Step} {r.Step}");
    var u: Range<uint> := 1u..5u;
    var v := u with(End := 4000000000u);
    Console.WriteLine($"{v.End} {u.End}");
    return 0;
  end Main;
end Program;
