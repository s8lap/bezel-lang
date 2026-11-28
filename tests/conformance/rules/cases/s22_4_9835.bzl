//! case: s22_4_9835
//! doc: spec
//! section: 22.4
//! title: an out owned class recipient captured by a lambda per pass is read through the lambda
//! rule: `out var name` declares a new variable inline.
//! cites: 22.4, 22.3, 27.5
//! expect: run
//! stdout: 19900
//! notes: Harvested from the #9691 (r43-rev-c172-9691) review (probes a04s, a05, a10, a12,
//!   a13i, a16, a17). Make fills an owned Box whose V is i and the lambda reads it. Trace:
//!   0 + 1 + ... + 199 = 19900. Measured on the parent of the #9691/#9693 fix: this row is
//!   red there (the base crashes at run time (exit -11)) and green on the tip.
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
      Make(out var b, i); var k := lambda() => b.V; sum := sum + k();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
