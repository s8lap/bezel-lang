//! case: s28_3_7_9980
//! doc: spec
//! section: 28.3.7
//! title: a closure stores a borrow and null in a captured local that the body never makes owned
//! rule: at a local its declaring body never makes owned, a closure may store a value, a
//!   runtime-managed value, `null` or a borrow
//! expect: run
//! output: 5
//!   5
//!   True
module Conf;
import System;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  public static method Main(): int
    using var cached := new Item(5);
    var last: Item? := null;
    var h := lambda() => do last := cached; end;
    var c := lambda() => do last := null; end;
    h(); h();
    Console.WriteLine(last!.V);
    h();
    Console.WriteLine(last!.V);
    c();
    Console.WriteLine(last = null);
    return 0;
  end Main;
end Program;
