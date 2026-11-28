//! case: s22_4_9832
//! doc: spec
//! section: 22.4
//! title: an out var string recipient captured by a lambda sees a later copy-out into the same
//!   variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 22.4, 22.3, 27.5
//! expect: run
//! stdout: 1390
//! notes: Harvested from the #9691 (r43-rev-c172-9691) review (probes a04s, a05, a10, a12,
//!   a13i, a16, a17). The second call copies a new string out into the existing recipient
//!   z, and the earlier lambda sees it (modifications are visible both ways, 27.5). Trace:
//!   the loop adds 2 * len("s" + i) per pass; the lengths are 10 of 2, 90 of 3, 100 of 4 =
//!   690, doubled = 1380. After the loop z = "s1234" has length 5, read through kz and
//!   directly: +10. Total 1390. Measured on the parent of the #9691/#9693 fix: this row is
//!   red there (the base crashes at run time (exit -6)) and green on the tip.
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
    var i := 0;
    while i < 200 do
      FreshS(out var g, i); var k := lambda() => g.Length; sum := sum + k() + g.Length; i := i + 1;
    end while;
    FreshS(out var z, 7); var kz := lambda() => z.Length; FreshS(out z, 1234); sum := sum + kz() + z.Length;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
