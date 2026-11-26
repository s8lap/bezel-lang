//! case: s29_11_9904
//! doc: spec
//! section: 29.11
//! title: a for over a stored GroupBy after a Count on it is a compile error
//! rule: A second enumeration, or any other use after the first, is a compile error where the flow analysis
//!   can see it statically
//! cites: 29.11, l5
//! expect: reject
//! diagnostic: already
//! notes: Harvested from the F5 stored-GroupBy review (r43-rev-c97-f5-ff, probe n05_count_then_for). Same rule
//!   as the for-twice reject, reached through a terminal operator first.
module Conf;

import System;

public class Program
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var g := xs.GroupBy(lambda(x) => x mod 3);
    var t := g.Count();
    for var gr in g do t := t + 1000; end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
