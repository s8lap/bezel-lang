//! case: s22_4_9834
//! doc: spec
//! section: 22.4
//! title: an out var recipient captured by a lambda before a throw gives the right totals
//! rule: `out var name` declares a new variable inline.
//! cites: 22.4, 27.5
//! expect: run
//! stdout: 13794
//! notes: Harvested from the #9691 (r43-rev-c172-9691) review (probes a04s, a05, a10, a12,
//!   a13i, a16, a17). For i divisible by 3 the pass throws after the capture and adds 1 in
//!   the catch; otherwise it adds len("s" + i) + i. Trace: 67 multiples of 3 below 200
//!   give 67; the other passes add the sum of i (19900 - 6633 = 13267) and the string
//!   lengths (690 - 230 = 460). Total 67 + 13267 + 460 = 13794. Measured on the parent of
//!   the #9691/#9693 fix: this row is red there (the base crashes at run time (exit -6))
//!   and green on the tip.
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
      try
        FreshS(out var g, i); FreshN(out var h, i); var k := lambda() => g.Length + h();
        if i mod 3 = 0 then throw new Exception("x"); end if;
        sum := sum + k();
      catch var e: Exception =>
        sum := sum + 1;
      end try;
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
