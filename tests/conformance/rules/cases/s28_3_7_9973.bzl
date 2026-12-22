//! case: s28_3_7_9973
//! doc: spec
//! section: 28.3.7
//! title: the Dispose method reference over a captured owned local is a formation error
//! rule: The reference form is no exception: `d.Dispose` over a captured owned `d` is
//!   [§27.6](#sec-method-references)'s formation error
//! cites: 27.6
//! expect: reject
//! diagnostic: Dispose
//! issue: 7344
module Conf;
import System;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  public static method Main(): int
    var d := new Item(1);
    var g := lambda() => do var a: () -> () := d.Dispose; end;
    g();
    return 0;
  end Main;
end Program;
