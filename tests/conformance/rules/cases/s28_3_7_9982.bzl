//! case: s28_3_7_9982
//! doc: spec
//! section: 28.3.7
//! title: a closure assigns owned values to its own local
//! rule: Every other assignment to a captured local is unaffected
//! expect: run
//! output: 3
//!   3
//! notes: `t` is declared inside the closure, so it is not captured.
module Conf;
import System;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  public static method Main(): int
    var g := lambda() => do
      var t := new Item(2);
      t := new Item(3);
      Console.WriteLine(t.V);
    end;
    g(); g();
    return 0;
  end Main;
end Program;
