//! case: s22_4_9833
//! doc: spec
//! section: 22.4
//! title: an out var string recipient reassigned after a lambda captured it is read through the
//!   lambda
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 22.4, 27.5
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9691 (r43-rev-c172-9691) review (probes a04s, a05, a10, a12,
//!   a13i, a16, a17). The assignment g := "abc" happens after the capture and the lambda
//!   reads the variable, not a snapshot (27.5). Trace: 3 per pass over 200 passes = 600.
//!   Measured on the parent of the #9691/#9693 fix: this row is red there (the base
//!   crashes at run time (exit -6)) and green on the tip.
module Conf;
import System;
public class Box
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Box;
public class Program
  public static method FreshN(out x: () -> int, n: int) x := lambda() => n; end FreshN;
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  public static method FreshI(out x: int, n: int) x := n; end FreshI;
  public static method Make(out owned x: Box, n: int) x := new Box(n); end Make;
  public static method Put<T>(out x: T, v: T) x := v; end Put;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      FreshS(out var g, i); var k := lambda() => g.Length; g := "abc"; sum := sum + k();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
