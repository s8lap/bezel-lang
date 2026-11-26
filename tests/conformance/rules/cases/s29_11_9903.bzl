//! case: s29_11_9903
//! doc: spec
//! section: 29.11
//! title: a single for over a stored GroupBy is accepted and visits each element once
//! rule: A second enumeration, or any other use after the first, is a compile error where the flow analysis
//!   can see it statically
//! cites: 29.11, l5
//! expect: run
//! stdout: 7
//! notes: Harvested from the F5 stored-GroupBy review (r43-rev-c97-f5-ff, probe n04_for_twice (second loop
//!   removed)). Accepting twin of the second-enumeration reject.
module Conf;

import System;

public class Program
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var g := xs.GroupBy(lambda(x) => x mod 3);
    var t := 0;
    for var gr in g do t := t + gr.Count(); end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
