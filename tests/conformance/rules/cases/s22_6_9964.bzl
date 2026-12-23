//! case: s22_6_9964
//! doc: spec
//! section: 22.6
//! title: an out _ on a generic TryReceive of a class item disposes the received item once
//! rule: against `out owned T` the discarded value is an unbound owned temporary
//!   disposed at the end of the full statement
//! cites: 37.6, 30.15, 17.13
//! expect: run
//! stdout: d0 r d1 r d2 r 3
//! notes: rv-11097 probes/c7_gdis_itm
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public sealed class Item
  public readonly V: int;
  public constructor(v: int) V := v; end constructor;
  destructor Console.Write($"d{this.V} "); end destructor;
end Item;
public class G
  public static method Drop<T>(ch: Channel<T>): bool where T: sendable => ch.TryReceive(out _);
end G;
public class P
  public static method L(s: string?): int => (if s = null then 0 else s!.Length);
  static async method Work(k: int): Task<int>
    var t := 0;
    using var ch := new Channel<Item>();
    using var tx := ch.NewSender();
    tx.Send(new Item(k));
    if G.Drop<Item>(ch) then Console.Write("r "); t := t + 1; end if;
    if G.Drop<Item>(ch) then t := t + 1; end if;
    return t;
  end Work;
  public static async method Main(): Task<int>
    var tot := 0;
    for var k in 0..<3 do tot := tot + await P.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end P;
