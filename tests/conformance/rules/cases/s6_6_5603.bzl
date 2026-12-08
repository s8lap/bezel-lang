//! case: s6_6_5603
//! doc: spec
//! section: 6.6
//! title: ??= with a conditional right operand assigns that operand once and leaves
//!   its source local callable
//! rule: is not a read-modify-write: `x ??= e` assigns `e` only when `x`'s current
//!   value is null
//! cites: 7.7, 28.9
//! expect: run
//! output: 29900
//! issue: 9543
//! notes: f ??= (if i mod 2 = 0 then g else Mk(1)): f is null so it is assigned;
//!   even i: f!() = g() = i, plus g() = i -> 2i; odd i: f!() = 1, g() = i -> 1
//!   + i. Sum = 19800 + 10100 = 29900.
module Conf;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var g := Mk(i); var f: (() -> int)? := null; f ??= (if i mod 2 = 0 then g else Mk(1)); sum := sum + f!() + g();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
