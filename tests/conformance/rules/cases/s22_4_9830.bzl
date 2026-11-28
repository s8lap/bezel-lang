//! case: s22_4_9830
//! doc: spec
//! section: 22.4
//! title: a generic call's inline out var recipient, captured per pass, keeps its value at
//!   three types
//! rule: `out var name` declares a new variable inline.
//! cites: 22.4, 27.5, 22.3
//! expect: run
//! stdout: 21190
//! notes: Harvested from the #9691 (r43-rev-c172-9691) review (probes a04s, a05, a10, a12,
//!   a13i, a16, a17). Each pass declares fresh recipients s, f and bb (27.5) and the
//!   lambdas read them. Trace: the string lengths are len("v" + i): 10 values of 2, 90 of
//!   3, 100 of 4 = 690; the function values return i, sum 19900; the box value is 3 per
//!   pass = 600. Total 690 + 19900 + 600 = 21190. Measured on the parent of the
//!   #9691/#9693 fix: this row is red there (the base crashes at run time (exit -6)) and
//!   green on the tip.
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
    var b := new Box(3);
    for var i in 0 ..< 200 do
      Put<string>(out var s, $"v{i}"); var ks := lambda() => s.Length;
      Put<() -> int>(out var f, lambda() => i); var kf := lambda() => f();
      Put<Box>(out var bb, b); var kb := lambda() => bb.V;
      sum := sum + ks() + kf() + kb();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
