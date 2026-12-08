//! case: l6_8_5602
//! doc: stdlib
//! section: 6.8
//! title: two args over a two-parameter lambda bind no Spawn row
//! rule: public static method Spawn<A, R>(entry: (A) -> R, arg: A): owned Task<R>
//! cites: 6.8, 30.14
//! expect: reject
//! diagnostic: spawn takes at most one
//! issue: 10241
//! notes: Lambda twin of l6_8_5601: arity 2 matches two args, but no row takes two
//!   args.
module M;
import System;
import System.Threading;
public class C
  public static async method Main(): Task<int>
    using var t := Domain.Spawn(lambda(m: int, n: int) => m + n, 1, 2);
    var z := await t;
    Console.WriteLine(z);
    return 0;
  end Main;
end C;
