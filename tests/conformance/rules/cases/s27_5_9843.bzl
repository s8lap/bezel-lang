//! case: s27_5_9843
//! doc: spec
//! section: 27.5
//! title: a string indexer-setter parameter extended in the body loop is read at its final
//!   value by the chain
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 23.4, 23.3
//! expect: run
//! stdout: 6261
//! notes: Harvested from the #9702 (r43-rev-c176-9702) review (probes q1, q1c, q2, q3, q7, q9,
//!   q11). The parameter s is one variable per activation and the while loop appends "w"
//!   three times; every closure reads the final s (27.5). Trace: len(s) = 2 + digits(j *
//!   1000) + 3, and F() = 3 * len(s). digits(j * 1000) is 1 for j = 0, 4 for j = 1..9, 5
//!   for j = 10..99, 6 for j = 100..199, which sum to 1087; so the sum of len(s) is 200 *
//!   5 + 1087 = 2087 and 3 * 2087 = 6261. Measured on the parent of the #9702 fix: this
//!   row is red there (the base ends with an unhandled System.OverflowException) and green
//!   on the tip.
module Conf;
import System;
public class H
  public F: () -> int := lambda() => 0;
  public property [s: string]: int
    get => s.Length;
    set => do var f: () -> int := lambda(): int => 0;
      var q := 0;
      while q < 3 do s := s + "w"; var prev := f; f := lambda(): int => prev() + s.Length; q := q + 1; end while;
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
