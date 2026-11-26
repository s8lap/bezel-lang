//! case: l5_9904
//! doc: stdlib
//! section: 5
//! title: a stored GroupBy left early by a return inside its for loop returns the group's count
//! rule: Groups appear in first-occurrence-of-key order; elements within a group in source order
//! cites: 29.11
//! expect: run
//! stdout: 40000
//! notes: Harvested from the F5 stored-GroupBy review (r43-rev-c97-f5-ff, probe
//!   n20c_early_return_pure_scope_owned).
module Conf;

import System;

public class Program
  public static method F(xs: Array<int>): int
    var g := xs.GroupBy(lambda(x) => x mod 3);
    for var gr in g do
      if gr.Key = 2 then return gr.Count() * 100; end if;
    end for;
    return 0;
  end F;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0 ..< 200 do t := t + F(xs); end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
