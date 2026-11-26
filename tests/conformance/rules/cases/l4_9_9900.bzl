//! case: l4_9_9900
//! doc: stdlib
//! section: 4.9
//! title: Values.Sum over a Dictionary returned from a method yields the sum of the values
//! rule: The `Keys` and `Values` properties return read-only borrowing views
//! cites: 4.8, 28.3.11
//! expect: run
//! stdout: 300
//! notes: Harvested from the #9490 review (r43-rev-m194-9490, probe c1_return). Value-level pin of a terminal
//!   operator over a Dictionary's Keys/Values view; the temporary-snapshot leak is pinned by the gtest
//!   rows (this runner has no leak leg). No case depends on iteration order.
module Conf;

import System;

public class Program
  static method F(d: Dictionary<string, int>): int
    return d.Values.Sum();
  end F;
  public static method Main(): int
    using var d := new Dictionary<string, int>();
    d.Add("a", 1);
    d.Add("b", 2);
    var i := 0;
    var t := 0;
    while i < 100 do
      t := t + F(d);
      i := i + 1;
    end while;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
