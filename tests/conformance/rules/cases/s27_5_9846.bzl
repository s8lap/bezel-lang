//! case: s27_5_9846
//! doc: spec
//! section: 27.5
//! title: a setter body's loop local and for variable are fresh in every pass under the chain
//! rule: each execution of its declaration binds a fresh variable, so a lambda formed after it
//!   captures that execution's variable, and a later iteration's initializer writes a
//!   different one.
//! cites: 27.5, 23.4, 23.3
//! expect: run
//! stdout: 5661
//! notes: Harvested from the #9702 (r43-rev-c176-9702) review (probes q1, q1c, q2, q3, q7, q9,
//!   q11). q and t are declared per iteration, so each closure keeps its own q and t
//!   (27.5); s is the unwritten parameter. Trace: per call F() = sum over q = 0,1,2 of
//!   (len(s) + 1 + q) = 3 * len(s) + 6. Summing len(s) = 2 + digits(j * 1000) over 200
//!   calls gives 1487, so 3 * 1487 + 6 * 200 = 4461 + 1200 = 5661. Measured on the parent
//!   of the #9702 fix: green there too, a boundary row that guards against regression.
module Conf;
import System;
public class H
  public F: () -> int := lambda() => 0;
  public property [s: string]: int
    get => s.Length;
    set => do var f: () -> int := lambda(): int => 0;
      for var q in 0 ..< 3 do var t := s + q.ToString(); var prev := f; f := lambda(): int => prev() + t.Length + q; end for;
      F := f; end;
  end;
end H;
public class Program
  public static method Main(): int
    var h := new H();
    var a := 0;
    for var j in 0 ..< 200 do
      h["zz" + (j * 1000).ToString()] := j;
      a := a + h.F();
    end for;
    Console.WriteLine($"{a}");
    return 0;
  end Main;
end Program;
