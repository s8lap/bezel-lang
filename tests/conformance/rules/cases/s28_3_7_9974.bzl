//! case: s28_3_7_9974
//! doc: spec
//! section: 28.3.7
//! title: a closure may not store a new object in a captured local the body never makes owned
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
  public static method Main(): int
    var last: Item? := null;
    var g := lambda() => do last := new Item(1); end;
    g();
    return 0;
  end Main;
end Program;
