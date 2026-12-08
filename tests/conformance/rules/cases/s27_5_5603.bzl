//! case: s27_5_5603
//! doc: spec
//! section: 27.5
//! title: a closure over a generic local sees the local's value after it is
//!   reassigned
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 28.9
//! expect: run
//! output: 20100
//! issue: 9543
//! notes: Wrap2: t := x; w := lambda() => t; t := y. The lambda reads t at call
//!   time, so w() = y = Mk(i+1). f() = i+1; sum 20100.
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Wrap2<T>(x: T, y: T): () -> T var t: T := x; var w := lambda() => t; t := y; return w; end Wrap2;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var w := Program.Wrap2(Mk(i), Mk(i + 1)); var f := w(); sum := sum + f();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
