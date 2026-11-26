//! case: l4_9_9905
//! doc: stdlib
//! section: 4.9
//! title: Values.Sum read inside a lambda body returns the dictionary sum
//! rule: The `Keys` and `Values` properties return read-only borrowing views
//! cites: 4.8, 28.3.11
//! expect: run
//! stdout: 300
//! notes: Harvested from the #9490 review (r43-rev-m194-9490, probe c7_lambda_body). Value-level pin of a
//!   terminal operator over a Dictionary's Keys/Values view; the temporary-snapshot leak is pinned by the
//!   gtest rows (this runner has no leak leg). No case depends on iteration order.
module Conf;

import System;

public class Program
  public static method Main(): int
    using var d := new Dictionary<string, int>();
    d.Add("a", 1);
    d.Add("b", 2);
    var f := lambda() => d.Values.Sum();
    var i := 0;
    var n := 0;
    while i < 100 do
      n := n + f();
      i := i + 1;
    end while;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
