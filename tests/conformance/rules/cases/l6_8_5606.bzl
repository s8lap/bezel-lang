//! case: l6_8_5606
//! doc: stdlib
//! section: 6.8
//! title: a zero-argument lambda and a one-argument lambda with one arg are both
//!   admitted
//! rule: public static method Spawn<R>(entry: () -> R): owned Task<R>
//! cites: 30.14
//! expect: run
//! output: 9
//!   6
//! issue: 10241
//! notes: Spawn(lambda() => 9) is the zero-arg row, Spawn(lambda(n) => n + 1, 5)
//!   the one-arg row; awaits print 9 then 6 in program order.
module M;
import System;
import System.Threading;
public class C
  public static async method Main(): Task<int>
    using var t := Domain.Spawn(lambda() => 9);
    using var u := Domain.Spawn(lambda(n: int) => n + 1, 5);
    Console.WriteLine(await t);
    Console.WriteLine(await u);
    return 0;
  end Main;
end C;
