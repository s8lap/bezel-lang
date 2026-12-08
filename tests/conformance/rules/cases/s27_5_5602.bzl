//! case: s27_5_5602
//! doc: spec
//! section: 27.5
//! title: a lambda reads a nullable captured variable assigned by ??= after the
//!   lambda was created
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 6.6, 28.9
//! expect: run
//! output: 39800
//! issue: 9543
//! notes: f is null when h is created. f ??= Mk(i) assigns; f ??= Mk(i+1) does not.
//!   h() reads the captured f = Mk(i) -> i; f!() = i. Per i: 2i; sum 39800.
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f: (() -> int)? := null;
      var h := lambda() => (if f = null then 0 else f!());
      f ??= Mk(i);
      f ??= Mk(i + 1);
      total := total + h() + f!();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
