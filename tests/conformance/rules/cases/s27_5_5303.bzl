//! case: s27_5_5303
//! doc: spec
//! section: 27.5
//! title: the enclosing frame reads a captured variable while a lambda over it is held by a live lazy query
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 28.9
//! expect: run
//! output: 1392
//! issue: 9543
//! notes: Frame adds f(1) (always true, +1) to the query sum: k = 0: 1+1 = 2, k = 1:
//!   3+1 = 4, k >= 2: 6+1 = 7. 2 + 4 + 198*7 = 1392.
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
    var t := 0;
    if f(1) then t := t + 1; end if;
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
