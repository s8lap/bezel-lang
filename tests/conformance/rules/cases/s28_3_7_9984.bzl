//! case: s28_3_7_9984
//! doc: spec
//! section: 28.3.7
//! title: a closure stores fresh values in an owned field of a captured object, which disposes the first
//! rule: store it in an `owned` field of a captured object instead: a second run then disposes
//!   the first value on overwrite
//! cites: 28.7
//! expect: run
//! output: 1
//!   2
module Conf;
import System;
public class Item
  public V: int;
  public static D: int := 0;
  public constructor(v: int) V := v; end constructor;
  destructor
    Item.D := Item.D + 1;
  end destructor;
end Item;
public class Holder
  public owned F: Item? := null;
end Holder;
public class Program
  public static method Main(): int
    using var h := new Holder();
    var f := lambda(k: int) => do h.F := new Item(k); end;
    f(1);
    f(2);
    Console.WriteLine(Item.D);
    Console.WriteLine(h.F!.V);
    return 0;
  end Main;
end Program;
