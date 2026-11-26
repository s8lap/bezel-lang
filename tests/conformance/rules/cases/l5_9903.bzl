//! case: l5_9903
//! doc: stdlib
//! section: 5
//! title: a GroupBy over a group of a stored GroupBy keeps first-occurrence order at both levels
//! rule: Groups appear in first-occurrence-of-key order; elements within a group in source order
//! cites: 29.11
//! expect: run
//! stdout: 128400
//! notes: Harvested from the F5 stored-GroupBy review (r43-rev-c97-f5-ff, probe
//!   n07_nested_groupby_over_group).
module Conf;

import System;

public class Program
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12];
    var t := 0;
    for var i in 0 ..< 200 do
      var g := xs.GroupBy(lambda(x) => x mod 3);
      for var gr in g do
        var h := gr.GroupBy(lambda(x) => x mod 2);
        for var hh in h do t := t + gr.Key * 100 + hh.Key * 10 + hh.Count(); end for;
      end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
