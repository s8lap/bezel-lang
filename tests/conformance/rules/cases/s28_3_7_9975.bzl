//! case: s28_3_7_9975
//! doc: spec
//! section: 28.3.7
//! title: a closure may not store an owned-returning call result in a captured local
//! rule: Inside a closure, storing an owned value — any owned production (*Producers* above), a
//!   marked transfer, an `out owned` result — in a captured local or parameter is a compile
//!   error
//! expect: reject
//! diagnostic: cannot store an owned value in captured
module Conf;
import System;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  public static method Make(k: int): owned Item => new Item(k);
  public static method Main(): int
    var last: Item? := null;
    var g := lambda() => do last := Program.Make(1); end;
    g();
    return 0;
  end Main;
end Program;
