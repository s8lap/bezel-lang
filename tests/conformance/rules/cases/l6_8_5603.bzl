//! case: l6_8_5603
//! doc: stdlib
//! section: 6.8
//! title: a sendable class aggregating two values is admitted as the single owned
//!   arg
//! rule: public static method Spawn<A, R>(entry: (owned A) -> R, owned arg: A):
//!   owned Task<R>
//! cites: 30.14
//! expect: run
//! output: 3
//! issue: 10241
//! notes: The stdlib's remedy for several values: one sendable class. Ctx(1, 2);
//!   Run returns A + B = 3.
module M;
import System;
import System.Threading;
public sealed class Ctx
  public A: int;
  public B: int;
  public constructor(a: int, b: int) A := a; B := b; end constructor;
end Ctx;
public class W
  public static method Run(owned c: Ctx): int
    using var k := move c;
    return k.A + k.B;
  end Run;
end W;
public class C
  public static async method Main(): Task<int>
    using var t := Domain.Spawn(W.Run, new Ctx(1, 2));
    Console.WriteLine(await t);
    return 0;
  end Main;
end C;
