//! case: s27_5_5301
//! doc: spec
//! section: 27.5
//! title: a lambda held by a lazy query sees the captured variable reassigned before enumeration
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 28.9
//! expect: run
//! output: 1197
//! issue: 9543
//! notes: Where(lambda x => f(x)) captures the variable f, which is rebound to Mk(k
//!   + 1) before the loop runs. k = 0 sees x < 3 (sum 3), each k >= 1 sees all
//!   of [1,2,3] (6): 3 + 199*6 = 1197.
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
    var q := xs.Where(lambda(x: int) => f(x));
    f := Program.Mk(k + 1);
    var t := 0;
    for var x in q do t := t + x; end for;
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
