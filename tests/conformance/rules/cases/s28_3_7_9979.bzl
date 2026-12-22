//! case: s28_3_7_9979
//! doc: spec
//! section: 28.3.7
//! title: the captured-local store rule holds for a closure written under a null-conditional call
//! rule: Inside a closure, storing an owned value — any owned production (*Producers* above), a
//!   marked transfer, an `out owned` result — in a captured local or parameter is a compile
//!   error
//! expect: reject
//! diagnostic: cannot store an owned value in captured
module Conf;
import System;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Runner
  public method Go(f: () -> ()): int
    f();
    return 1;
  end Go;
end Runner;
public class Program
  public static method Main(): int
    var last: Item? := null;
    using var r: Runner? := new Runner();
    var z := r?.Go(lambda() => do last := new Item(1); end);
    return 0;
  end Main;
end Program;
