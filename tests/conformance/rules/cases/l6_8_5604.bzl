//! case: l6_8_5604
//! doc: stdlib
//! section: 6.8
//! title: an OwningArray of sendable elements is admitted as the single owned arg
//! rule: public static method Spawn<A, R>(entry: (owned A) -> R, owned arg: A):
//!   owned Task<R>
//! cites: 30.14
//! expect: run
//! output: 7
//! issue: 10241
//! notes: The stdlib's second remedy: OwningArray<Item> with items 3 and 4; Run
//!   returns k[0].V + k[1].V = 7.
module M;
import System;
import System.Threading;
public sealed class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class W
  public static method Run(owned a: OwningArray<Item>): int
    using var k := move a;
    return k[0].V + k[1].V;
  end Run;
end W;
public class C
  public static async method Main(): Task<int>
    var arr := new OwningArray<Item>();
    arr.Add(new Item(3)); arr.Add(new Item(4));
    using var t := Domain.Spawn(W.Run, move arr);
    Console.WriteLine(await t);
    return 0;
  end Main;
end C;
