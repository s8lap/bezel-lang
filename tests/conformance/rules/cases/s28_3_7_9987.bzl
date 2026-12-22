//! case: s28_3_7_9987
//! doc: spec
//! section: 28.3.7
//! title: a closure in a for source may not replace a captured owned local
//! rule: assignment to it, a marked transfer from it, an explicit `Dispose()` or discard of it,
//!   and every other owned-consuming use of it are compile errors
//! expect: reject
//! diagnostic: captured owned binding
//! issue: 10944
module Conf;
import System;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  static method Ap(f: () -> int): int => f();
  public static method Main(): int
    var o := new Item(1);
    for var i in 0..<Program.Ap(lambda() => do o := new Item(2); return 1; end) do
      Console.WriteLine(o.V);
    end for;
    return 0;
  end Main;
end Program;
