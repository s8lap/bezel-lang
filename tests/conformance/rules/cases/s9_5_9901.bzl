//! case: s9_5_9901
//! doc: spec
//! section: 9.5
//! title: a with copy of a Range over byte replaces Start and End within the byte domain
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged
//! cites: 16.3
//! expect: run
//! output: 250 255 0 255 200
//!   6
//! notes: Harvested from the #9473 review (r43-rev-m193-9473, probe a_byte). Range<T> is a record (stdlib 9.8:
//!   Start, End, Step, IsEndInclusive).
module Conf;

import System;

public class Program
  public static method Main(): int
    var lo: byte := 0;
    var hi: byte := 200;
    var a: byte := 250;
    var z: byte := 255;
    var r := lo..hi;
    var s := r with(Start := a, End := z);
    var t := r with(End := z);
    Console.WriteLine($"{s.Start} {s.End} {t.Start} {t.End} {r.End}");
    var cnt := 0;
    for var x in s do cnt := cnt + 1; end for;
    Console.WriteLine($"{cnt}");
    return 0;
  end Main;
end Program;
