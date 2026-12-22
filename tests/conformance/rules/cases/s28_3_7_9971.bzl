//! case: s28_3_7_9971
//! doc: spec
//! section: 28.3.7
//! title: a local is owned for the closure rule when the body gives it an owned value by ??=
//! rule: An owned local is, for this rule, one that its declaring body gives an owned value
//!   anywhere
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
    o ??= new Item(1);
    f();
    return 0;
  end Main;
end Program;
