//! case: s28_3_8_9976
//! doc: spec
//! section: 28.3.8
//! title: a closure may not store a borrow of its own local in a captured outer local
//! rule: A borrow may not be assigned to a local whose scope strictly encloses the borrow's
//!   source's scope
//! expect: reject
//! diagnostic: would outlive its source
//! issue: 11004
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
      var t := new Item(3);
      last := t;
    end;
    g();
    Console.WriteLine(last!.V);
    return 0;
  end Main;
end Program;
