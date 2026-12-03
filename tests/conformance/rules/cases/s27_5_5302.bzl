//! case: s27_5_5302
//! doc: spec
//! section: 27.5
//! title: two lambdas sharing one captured variable stay valid when the inner-scope query dies first
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 28.9
//! expect: run
//! output: 1272
//! issue: 9543
//! notes: f = (x < k+2). k = 0: q1 sums 1, q2 sums 10*(2+3) = 50, total 51; k = 1:
//!   q1 = 3, q2 = 30, total 33; k >= 2: q1 = 6. 51 + 33 + 198*6 = 1272.
module M;
import System;
type Fn := (int) -> bool;
type Mk := () -> Fn;
public class H
  public p: Fn;
  public constructor(k0: int) var k := k0; this.p := lambda(x: int) => x < k + 2; end constructor;
end H;
public class Holder
  public g: Fn;
  public constructor() this.g := lambda(x: int) => false; end constructor;
end Holder;
public class Program
  static method Mk(k: int): Fn return lambda(x: int) => x < k + 2; end Mk;
  static method Run(xs: Array<int>, k: int): int
    var f: Fn := Program.Mk(k);
    var t := 0;
    var q2 := xs.Where(lambda(x: int) => not f(x));
    if k >= 0 then
      var q1 := xs.Where(lambda(x: int) => f(x));
      for var x in q1 do t := t + x; end for;
    end if;
    for var x in q2 do t := t + 10 * x; end for;
    return t;
  end Run;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var xs: Array<int> := [1, 2, 3];
      t := t + Program.Run(xs, i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
