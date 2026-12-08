//! case: s28_9_5623
//! doc: spec
//! section: 28.9
//! title: a generic method calling a reassigned function-typed local and the
//!   original returns both results
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 14.1
//! expect: run
//! output: 40000
//! issue: 9543
//! notes: CallOnly(h, h2, ...): z := x; z := y; returns f(z) + f(x) = g(h2) + g(h)
//!   = (i+1) + i. Per i: 2i + 1; sum 40000.
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method CallOnly<T>(x: T, y: T, f: (T) -> int): int var z := x; z := y; return f(z) + f(x); end CallOnly;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var h := Mk(i); var h2 := Mk(i + 1); sum := sum + Program.CallOnly(h, h2, lambda(g: () -> int) => g());
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
