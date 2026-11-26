//! case: s9_5_9902
//! doc: spec
//! section: 9.5
//! title: a with copy of a Range over char replaces End
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged
//! cites: 16.3
//! expect: run
//! stdout: ABCD A
//! notes: Harvested from the #9473 review (r43-rev-m193-9473, probe d_char). Range<T> is a record (stdlib 9.8:
//!   Start, End, Step, IsEndInclusive).
module Conf;

import System;

public class Program
  public static method Main(): int
    var r := 'A'..'F';
    var s := r with(End := 'D');
    var sb := "";
    for var ch in s do sb := sb + ch.ToString(); end for;
    Console.WriteLine($"{sb} {s.Start}");
    return 0;
  end Main;
end Program;
