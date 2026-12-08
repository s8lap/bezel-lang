//! case: s27_5_5606
//! doc: spec
//! section: 27.5
//! title: a captured function local reassigned each loop iteration is read at its
//!   current value
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 28.9
//! expect: run
//! output: 81200
//! issue: 9543
//! notes: Run(n): h := Mk(n); loop j = 0..2: h := Mk(n+j); k := lambda() => h() +
//!   1; r += k() = n+j+1. r = 3n + 6; the final h() = n + 2. Total 4n + 8; sum
//!   81200.
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int
    return lambda() => n;
  end Mk;
  public static method Run(n: int): int
    var r := 0;
    var h := Mk(n);
    for var i in 0 ..< 3 do
      h := Mk(n + i);
      var k := lambda() => h() + 1;
      r := r + k();
    end for;
    return r + h();
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
