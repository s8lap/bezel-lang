//! case: s14_1_9993
//! doc: spec
//! section: 14.1
//! title: a function type returning owned T gives the caller each value it mints
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 27.1, 37.6
//! expect: run
//! stdout: 39800
//! issue: 11102
//! notes: rv-11097 probes/f3_ret_g_itm
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public sealed class Item
  public readonly V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class R<T>
  public scoped F: () -> owned T;
  public constructor(scoped f: () -> owned T) F := f; end constructor;
end R;
public class P
  public static method L(s: string?): int => (if s = null then 0 else s!.Length);
  static async method Work(k: int): Task<int>
    var t := 0;
    using var d := new R<Item>(lambda() => new Item(k));
    using var a := d.F();
    using var b: Item := d.F();
    t := t + a.V + b.V;
    return t;
  end Work;
  public static async method Main(): Task<int>
    var tot := 0;
    for var k in 0..<200 do tot := tot + await P.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end P;
