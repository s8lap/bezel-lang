//! case: s23_3_9870
//! doc: spec
//! section: 23.3
//! title: a static property setter's `value` captured by a closure chain is a fresh variable
//!   per assignment
//! rule: The implicit setter parameter is `value`. It is a parameter of the setter
//! cites: 23.3, 27.5
//! expect: run
//! stdout: 1487
//! notes: Harvested from the #9702 (r43-rev-c176-9702) review (probes q1, q1c, q2, q3, q7, q9,
//!   q11). `value` is a parameter of the setter, so each assignment has its own `value`
//!   and the closures of different assignments capture different variables (23.3, 27.5).
//!   Trace: the chain sums len("zz" + j * 1000) over j = 0..199 = 1487. Measured on the
//!   parent of the #9702 fix: green there too, a boundary row that guards against
//!   regression.
module Conf;
import System;
public class Hd
  public G: () -> int := lambda() => 0;
end Hd;
public class H
  public static readonly Hold: Hd := new Hd();
  public static property P: string
    get => "x";
    set => do var prev := Hold.G; Hold.G := lambda(): int => prev() + value.Length; end;
  end;
end H;
public class Program
  public static method Main(): int
    for var j in 0 ..< 200 do
      H.P := "zz" + (j * 1000).ToString();
    end for;
    Console.WriteLine($"{H.Hold.G()}");
    return 0;
  end Main;
end Program;
