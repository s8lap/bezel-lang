//! case: s9_5_9914
//! doc: spec
//! section: 9.5
//! title: a with copy of a stepped Range replaces End, keeps Step, and leaves the source unchanged
//! rule: `with` produces a copy with the named fields replaced
//! cites: 16.3, 16.4
//! expect: run
//! output: 12 3 9
//!   22
//! notes: Harvested from the #9473 review via r43-rev-c108-staging-reds (probe range_with, reshaped to
//!   a nonzero step; the zero-step shape is an open spec question and is left out). Range<T> is a
//!   record whose End and Step are declared properties (spec 16.3).
module Conf;

import System;

public class Program
  public static method Main(): int
    var r := 1..9 step 3;
    var s := r with(End := 12);
    Console.WriteLine($"{s.End} {s.Step} {r.End}");
    var n := 0;
    for var x in s do n := n + x; end for;
    Console.WriteLine($"{n}");
    return 0;
  end Main;
end Program;
