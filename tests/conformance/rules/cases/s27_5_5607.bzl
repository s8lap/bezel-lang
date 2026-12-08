//! case: s27_5_5607
//! doc: spec
//! section: 27.5
//! title: a lambda assigning its captured function parameter is visible to the
//!   enclosing method
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 28.9
//! expect: run
//! output: 127150
//! issue: 9543
//! notes: Use(p, i): when i is even r() = a+1 is added; the result adds p() = a =
//!   i. Wr(p, q, i): when i mod 3 = 0, w() runs p := q inside the lambda and
//!   returns 1, so the final p() is q's b = 2i (visible outside, §27.5);
//!   otherwise p() = a = i. Sum over i in 0..299 = 127150.
module M;
import System;
public class Program
  public static method Use(p: () -> int, k: int): int
    var t := 0;
    if k mod 2 = 0 then
      var r := lambda(): int => p() + 1;
      t := t + r();
    end if;
    return t + p();
  end Use;
  public static method Wr(p: () -> int, q: () -> int, k: int): int
    var t := 0;
    if k mod 3 = 0 then
      var w := lambda(): int => do p := q; return 1; end;
      t := t + w();
    end if;
    return t + p();
  end Wr;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 300 do
      var a := i; var b := i * 2;
      sum := sum + Use(lambda() => a, i) + Wr(lambda() => a, lambda() => b, i);
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
