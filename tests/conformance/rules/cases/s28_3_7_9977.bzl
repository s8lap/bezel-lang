//! case: s28_3_7_9977
//! doc: spec
//! section: 28.3.7
//! title: a closure may not receive an out owned result into a captured local
//! rule: Inside a closure, storing an owned value — any owned production (*Producers* above), a
//!   marked transfer, an `out owned` result — in a captured local or parameter is a compile
//!   error
//! expect: reject
//! diagnostic: captured
module Conf;
import System;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  public static method Fill(out owned x: Item?): bool
    x := new Item(7);
    return true;
  end Fill;
  public static method Main(): int
    var last: Item? := null;
    var g := lambda() => do var ok := Program.Fill(out last); end;
    g();
    return 0;
  end Main;
end Program;
