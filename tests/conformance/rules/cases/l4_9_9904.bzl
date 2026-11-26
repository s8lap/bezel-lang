//! case: l4_9_9904
//! doc: stdlib
//! section: 4.9
//! title: Values.Sum and Values.Max in a loop with break and continue read the dictionary each time
//! rule: The `Keys` and `Values` properties return read-only borrowing views
//! cites: 4.8, 28.3.11
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9490 review (r43-rev-m194-9490, probe c6_loop_break_continue). Value-level pin
//!   of a terminal operator over a Dictionary's Keys/Values view; the temporary-snapshot leak is pinned
//!   by the gtest rows (this runner has no leak leg). No case depends on iteration order.
module Conf;

import System;

public class Program
  public static method Main(): int
    using var d := new Dictionary<string, int>();
    d.Add("a", 1);
    d.Add("b", 2);
    var i := 0;
    var n := 0;
    while true do
      i := i + 1;
      if i > 100 then break; end if;
      if d.Values.Sum() = 3 then
        n := n + d.Values.Max();
        continue;
      end if;
      n := n + 1000;
    end while;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
