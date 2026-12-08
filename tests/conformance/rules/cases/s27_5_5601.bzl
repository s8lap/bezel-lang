//! case: s27_5_5601
//! doc: spec
//! section: 27.5
//! title: a captured lambda parameter assigned by ??= twice is read through the
//!   closure at each call
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 28.9, 7.7
//! expect: run
//! output: 63300
//! issue: 9543
//! notes: g is a captured parameter of the h lambda, so c() reads its current
//!   value. h(null, i): a = c() = 0 (g null); g ??= Mk(i) assigns; g ??=
//!   Mk(i+1) does not; c() = 2i; g!() = i; result 3i. h(k, i) with k = Mk(3):
//!   a = 6, both ??= are no-ops, c() = 6, g!() = 3, result 15; plus k() = 3.
//!   Per i: 3i + 18; the sum over 0..199 is 63300.
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    var h := lambda(g: Fn?, n: int): int => do
      var c := lambda() => (if g = null then 0 else g!()) * 2;
      var a := c();
      g ??= Mk(n);
      g ??= Mk(n + 1);
      return a + c() + g!();
    end;
    for var i in 0 ..< 200 do
      total := total + h(null, i);
      var k := Mk(3); total := total + h(k, i) + k();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
