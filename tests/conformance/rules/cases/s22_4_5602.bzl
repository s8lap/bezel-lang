//! case: s22_4_5602
//! doc: spec
//! section: 22.4
//! title: an inline out var function value is callable directly and through a
//!   closure in nested loops
//! rule: `out var name` declares a new variable inline.
//! cites: 28.9
//! expect: run
//! output: 160000
//! issue: 9543
//! notes: Use(n): for j in 0..<2: FreshN(out var h, n+j); three k() calls = 3(n+j)
//!   plus h() = n+j. Total 4n + 4(n+1) = 8n + 4; sum 160000.
module M;
import System;
public class Program
  public static method FreshN(out x: () -> int, n: int) x := lambda() => n; end FreshN;

  public static method Use(n: int): int
    var r := 0;
    for var i in 0 ..< 2 do
      FreshN(out var h, n + i);
      for var j in 0 ..< 3 do var k := lambda() => h(); r := r + k(); end for;
      r := r + h();
    end for;
    return r;
  end Use;

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Use(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
