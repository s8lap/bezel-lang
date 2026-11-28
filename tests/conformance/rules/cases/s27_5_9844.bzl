//! case: s27_5_9844
//! doc: spec
//! section: 27.5
//! title: an unwritten string indexer-setter parameter captured per call is a fresh variable
//!   each call
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 23.4, 23.3
//! expect: run
//! stdout: 1487
//! notes: Harvested from the #9702 (r43-rev-c176-9702) review (probes q1, q1c, q2, q3, q7, q9,
//!   q11). Each setter call is a new activation, so each captured s is a different
//!   variable holding that call's key (27.5, 23.4). Trace: the chain sums len("zz" + j *
//!   1000) = 2 + digits(j * 1000) over j = 0..199 = 400 + 1087 = 1487. Measured on the
//!   parent of the #9702 fix: green there too, a boundary row that guards against
//!   regression.
module Conf;
import System;
public class H
  public G: () -> int := lambda() => 0;
  public property [s: string]: int
    get => s.Length;
    set => do var prev := G; G := lambda(): int => prev() + s.Length; end;
  end;
end H;
public class Program
  public static method Main(): int
    var h := new H();
    for var j in 0 ..< 200 do
      h["zz" + (j * 1000).ToString()] := j;
    end for;
    Console.WriteLine($"{h.G()}");
    return 0;
  end Main;
end Program;
