//! case: s22_4_9836
//! doc: spec
//! section: 22.4
//! title: a lambda formed before an out argument into an existing local sees the copied-out
//!   value
//! rule: an `out` parameter is the callee's slot for the call, copied out on normal return.
//! cites: 22.3, 22.4, 27.5
//! expect: run
//! stdout: 20590
//! notes: Harvested from the #9691 (r43-rev-c172-9691) review (probes a04s, a05, a10, a12,
//!   a13i, a16, a17). A base-green boundary: the recipients are existing locals, not
//!   inline out vars, so the #9691 fresh cell is not involved. The lambdas read g and s
//!   after the copy-out. Trace: the function result is i, sum 19900; the string "s" + i
//!   has length 1 + digits(i): 690 over 200 passes. Total 20590. Measured on the parent of
//!   the #9691/#9693 fix: green there too, a boundary row that guards against regression.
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
      var g: () -> int := lambda() => 0; var k := lambda() => g(); FreshN(out g, i); sum := sum + k();
      var s := ""; var ks := lambda() => s.Length; FreshS(out s, i); sum := sum + ks();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
