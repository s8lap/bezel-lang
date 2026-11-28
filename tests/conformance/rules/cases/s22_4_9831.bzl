//! case: s22_4_9831
//! doc: spec
//! section: 22.4
//! title: an int out var recipient captured in a nested if and read after the block keeps the
//!   filled value
//! rule: `out var name` declares a new variable inline.
//! cites: 22.4, 27.5, 22.3
//! expect: run
//! stdout: 39700
//! notes: Harvested from the #9691 (r43-rev-c172-9691) review (probes a04s, a05, a10, a12,
//!   a13i, a16, a17). g is filled with i by the call and read both inside the capturing
//!   lambda and after the if block. Trace: the plain reads sum to 0 + 1 + ... + 199 =
//!   19900; the lambda adds 2 * i for even i only, 2 * (0 + 2 + ... + 198) = 2 * 9900 =
//!   19800. Total 39700. Measured on the parent of the #9691/#9693 fix: this row is red
//!   there (the base prints 0 instead of 39700) and green on the tip.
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
      FreshI(out var g, i); if i mod 2 = 0 then var k := lambda() => g * 2; sum := sum + k(); end if; sum := sum + g;
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
