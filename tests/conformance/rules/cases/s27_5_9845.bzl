//! case: s27_5_9845
//! doc: spec
//! section: 27.5
//! title: an int indexer-setter parameter written once per call and captured gives each call
//!   its own variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 23.4, 23.3
//! expect: run
//! stdout: 20100
//! notes: Harvested from the #9702 (r43-rev-c176-9702) review (probes q1, q1c, q2, q3, q7, q9,
//!   q11). Each call writes its own n once (n := n + 1) and the closure of that call reads
//!   it. Trace: the chain sums j + 1 over j = 0..199 = 19900 + 200 = 20100. Measured on
//!   the parent of the #9702 fix: green there too, a boundary row that guards against
//!   regression.
module Conf;
import System;
public class H
  public G: () -> int := lambda() => 0;
  public property [n: int]: int
    get => n;
    set => do n := n + 1; var prev := G; G := lambda(): int => prev() + n; end;
  end;
end H;
public class Program
  public static method Main(): int
    var h := new H();
    for var j in 0 ..< 200 do
      h[j] := j;
    end for;
    Console.WriteLine($"{h.G()}");
    return 0;
  end Main;
end Program;
