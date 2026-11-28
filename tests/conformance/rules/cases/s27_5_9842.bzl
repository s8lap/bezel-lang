//! case: s27_5_9842
//! doc: spec
//! section: 27.5
//! title: an int setter parameter written in the setter's body loop is one variable for the
//!   chain
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 23.4, 23.3
//! expect: run
//! stdout: 61500
//! notes: Harvested from the #9702 (r43-rev-c176-9702) review (probes q1, q1c, q2, q3, q7, q9,
//!   q11). The indexer parameter n is one variable per setter activation, written three
//!   times in the loop, and the closures read the variable, not a snapshot (27.5). Trace:
//!   after the loop n = j + 3, and the chain adds n three times, so F() = 3 * (j + 3). Sum
//!   over j = 0..199: 3 * (19900 + 600) = 61500. The base printed 60900, the per-pass
//!   snapshot sum, with no crash: a silent wrong output that no committed row pinned.
//!   Measured on the parent of the #9702 fix: this row is red there (the base prints 60900
//!   instead of 61500) and green on the tip.
module Conf;
import System;
public class H
  public F: () -> int := lambda() => 0;
  public property [n: int]: int
    get => n;
    set => do var f: () -> int := lambda(): int => 0;
      for var q in 0 ..< 3 do n := n + 1; var prev := f; f := lambda(): int => prev() + n; end for;
      F := f; end;
  end;
end H;
public class Program
  public static method Main(): int
    var h := new H();
    var a := 0;
    for var j in 0 ..< 200 do
      h[j] := 0;
      a := a + h.F();
    end for;
    Console.WriteLine($"{a}");
    return 0;
  end Main;
end Program;
