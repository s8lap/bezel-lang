//! case: s9_5_9900
//! doc: spec
//! section: 9.5
//! title: a with copy of a Range replaces End and Start with null and leaves the source unchanged
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged
//! cites: 16.3
//! expect: run
//! output: null 1 True null 7 True 5 False
//!   4
//! notes: Harvested from the #9473 review (r43-rev-m193-9473, probe b_open). Range<T> is a record (stdlib 9.8:
//!   Start, End, Step, IsEndInclusive).
module Conf;

import System;

public class Program
  public static method Main(): int
    var r := 1..5;
    var s := r with(End := null);
    var t := s with(End := 7) with(Start := null);
    Console.WriteLine($"{s.End} {s.Start} {s.IsOpenEnded} {t.Start} {t.End} {t.IsOpenEnded} {r.End} {r.IsOpenEnded}");
    var n: int? := 4;
    var u := r with(End := n);
    Console.WriteLine($"{u.End}");
    return 0;
  end Main;
end Program;
