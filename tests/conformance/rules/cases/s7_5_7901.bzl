//! case: s7_5_7901
//! doc: spec
//! section: 7.5
//! title: a ?. call of a permuted-head extension binds the block parameters through the receiver type
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5, 26.4
//! expect: run
//! output: hi
//!   7
module Conf;

import System;
import System.Collections.Generic;

public class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V)
    this.a := x;
    this.b := y;
  end constructor;
end Pair;

extension Pair<V, K>
  public method First(): V
    return this.a;
  end First;

  public method Second(): K
    return this.b;
  end Second;
end extension;

public class Program
  public static method Main(): int
    var p: Pair<string, int>? := new Pair<string, int>("hi", 7);
    var r := p?.First();
    var s := p?.Second();
    Console.WriteLine(r ?? "null");
    Console.WriteLine((s ?? -1).ToString());
    return 0;
  end Main;
end Program;
