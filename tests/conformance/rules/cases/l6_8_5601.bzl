//! case: l6_8_5601
//! doc: stdlib
//! section: 6.8
//! title: two args over a two-parameter static method reference bind no Spawn row
//! rule: public static method Spawn<A, R>(entry: (A) -> R, arg: A): owned Task<R>
//! cites: 6.8, 30.14
//! expect: reject
//! diagnostic: spawn takes at most one
//! issue: 10241
//! notes: The entry's arity (2) equals the spawn argument count (2), so the
//!   arity-mismatch rules do not apply; every Spawn row takes the entry plus
//!   at most one arg, so none binds.
module M;
import System;
import System.Threading;
public class Worker
  public static method Make(a: int, b: int): int
    return a + b;
  end Make;
end Worker;
public class C
  public static async method Main(): Task<int>
    using var t := Domain.Spawn(Worker.Make, 1, 2);
    var z := await t;
    Console.WriteLine(z);
    return 0;
  end Main;
end C;
