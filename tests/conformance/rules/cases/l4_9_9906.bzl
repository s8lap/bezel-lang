//! case: l4_9_9906
//! doc: stdlib
//! section: 4.9
//! title: Values.Sum as a call argument yields the sum
//! rule: The `Keys` and `Values` properties return read-only borrowing views
//! cites: 4.8, 28.3.11
//! expect: run
//! stdout: 1200
//! notes: Harvested from the #9490 review (r43-rev-m194-9490, probe v14_sum_arg). Value-level pin of a
//!   terminal operator over a Dictionary's Keys/Values view; the temporary-snapshot leak is pinned by the
//!   gtest rows (this runner has no leak leg). No case depends on iteration order.
module Conf;

import System;

public class Program
  public static method Main(): int
    using var d := new Dictionary<string, int>();
    d.Add("a", 1);
    d.Add("b", 2);
    d.Add("c", 3);
    var i := 0;
    var t := 0;
    while i < 200 do
      t := t + Math.Max(d.Values.Sum(), 3);
      i := i + 1;
    end while;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
