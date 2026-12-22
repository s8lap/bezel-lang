//! case: s28_3_7_9978
//! doc: spec
//! section: 28.3.7
//! title: a closure may not store an owned value in a captured parameter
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
  public static method Take(p: Item)
    var g := lambda() => do p := new Item(2); end;
    g();
  end Take;
  public static method Main(): int
    using var i := new Item(1);
    Program.Take(i);
    return 0;
  end Main;
end Program;
