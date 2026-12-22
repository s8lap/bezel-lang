//! case: s28_3_7_9985
//! doc: spec
//! section: 28.3.7
//! title: a closure reads a captured owned iteration variable
//! rule: reads borrow (the producers rows above)
//! cites: 29.2
//! expect: run
//! output: 3
//! issue: 11003
module Conf;
import System;
import System.Collections;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  public static method Gen(): IOwningEnumerable<Item>
    yield return new Item(1);
    yield return new Item(2);
  end Gen;
  public static method Main(): int
    var s := 0;
    for var x in Program.Gen() do
      var g := lambda() => x.V;
      s := s + g();
    end for;
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
