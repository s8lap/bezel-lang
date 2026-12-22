//! case: s28_3_7_9969
//! doc: spec
//! section: 28.3.7
//! title: a closure may not clear a local that the body makes owned only after the closure is formed
//! rule: The closure can run at any point after its formation, so the test does not follow the
//!   flow.
//! expect: reject
//! diagnostic: captured owned binding
module Conf;
import System;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  public static method Main(): int
    var o: Item? := null;
    var f := lambda() => do o := null; end;
    o := new Item(1);
    f();
    return 0;
  end Main;
end Program;
