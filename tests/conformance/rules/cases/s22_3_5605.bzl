//! case: s22_3_5605
//! doc: spec
//! section: 22.3
//! title: a generic out parameter delivers a function value held by a still-live
//!   local
//! rule: `out` — output parameter. The caller writes `out`. The variable need not
//!   be initialized before the call.
//! cites: 28.9
//! expect: run
//! output: 39800
//! issue: 9543
//! notes: g := lambda() => i; Put<() -> int>(out var f, g) stores g into f. kf() =
//!   f() = i; g() = i. Per i: 2i; sum 39800.
module Conf;
import System;
public class Program
  public static method Put<T>(out x: T, v: T) x := v; end Put;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var g := lambda() => i; Put<() -> int>(out var f, g); var kf := lambda() => f(); sum := sum + kf() + g();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
