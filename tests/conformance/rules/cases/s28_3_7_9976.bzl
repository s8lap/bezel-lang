//! case: s28_3_7_9976
//! doc: spec
//! section: 28.3.7
//! title: a closure may not move its own owned local into a captured local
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
    var g := lambda() => do
      var t := new Item(1);
      last := move t;
    end;
    g();
    return 0;
  end Main;
end Program;
