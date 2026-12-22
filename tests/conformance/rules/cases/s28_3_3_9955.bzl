//! case: s28_3_3_9955
//! doc: spec
//! section: 28.3.3
//! title: an owned value may not be assigned to a plain class-typed parameter
//! rule: a borrowed-state LHS requires a borrow (or `null`) RHS
//! expect: reject
//! diagnostic: borrow
//! issue: 10947
module Conf;
import System;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  public static method Take(p: Item)
    p := new Item(3);
  end Take;
  public static method Main(): int
    using var c := new Item(1);
    Program.Take(c);
    return 0;
  end Main;
end Program;
