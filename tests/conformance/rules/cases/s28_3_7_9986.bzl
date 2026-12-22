//! case: s28_3_7_9986
//! doc: spec
//! section: 28.3.7
//! title: an expression-bodied method's closure may not dispose a captured owned parameter
//! rule: a closure cannot consume, reassign, or dispose a captured owned binding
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
  static method Q(owned o: Item): int => Program.Ap(lambda() => do o.Dispose(); return o.V; end);
  public static method Main(): int
    Console.WriteLine(Program.Q(new Item(1)));
    return 0;
  end Main;
end Program;
