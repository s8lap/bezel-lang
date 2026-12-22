//! case: s28_3_7_9983
//! doc: spec
//! section: 28.3.7
//! title: a closure returns a fresh value under an owned return type and the body stores it
//! rule: The remedy is to return the value from the closure under an `owned` return type and
//!   store it in the declaring body.
//! expect: run
//! output: 4
module Conf;
import System;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  public static method Main(): int
    var make: (int) -> owned Item := lambda(k) => new Item(k);
    var last: Item? := null;
    last := make(3);
    last := make(4);
    Console.WriteLine(last!.V);
    return 0;
  end Main;
end Program;
