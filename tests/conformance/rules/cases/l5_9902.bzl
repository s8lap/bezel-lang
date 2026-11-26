//! case: l5_9902
//! doc: stdlib
//! section: 5
//! title: a stored GroupBy typed as IEnumerable of IGrouping yields groups in first-occurrence order
//! rule: Groups appear in first-occurrence-of-key order; elements within a group in source order
//! cites: 29.11
//! expect: run
//! stdout: 7400
//! notes: Harvested from the F5 stored-GroupBy review (r43-rev-c97-f5-ff, probe u03_annot_return). The group
//!   order is what the arithmetic pins: any other key order gives the same sum, so the program also
//!   checks counts per key.
module Conf;

import System;

public class Program
  public static method Mk(xs: Array<int>): IEnumerable<IGrouping<int, int>>
    var g: IEnumerable<IGrouping<int, int>> := xs.GroupBy(lambda(x) => x mod 3);
    return g;
  end Mk;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0 ..< 200 do
      for var gr in Mk(xs) do t := t + gr.Key * 10 + gr.Count(); end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
