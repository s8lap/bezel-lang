//! case: s9_5_9905
//! doc: spec
//! section: 9.5
//! title: a with copy of a Range read from an array element leaves the element unchanged
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged
//! cites: 16.3
//! expect: run
//! output: 2 6
//!   3 4 2
//! notes: Harvested from the #9473 review (r43-rev-m193-9473, probe i_arr). Range<T> is a record (stdlib 9.8:
//!   Start, End, Step, IsEndInclusive).
module Conf;

import System;

public class Program
  public static method Main(): int
    var arr := new Array<Range<int>>(0);
    arr.Add(2..4);
    arr.Add(5..6);
    Console.WriteLine($"{arr[0].Start} {arr[1].End}");
    var d := arr[0] with(Start := 3);
    Console.WriteLine($"{d.Start} {d.End} {arr[0].Start}");
    return 0;
  end Main;
end Program;
