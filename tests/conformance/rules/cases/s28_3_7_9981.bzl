//! case: s28_3_7_9981
//! doc: spec
//! section: 28.3.7
//! title: a closure stores a number, a string and a function value in captured locals
//! rule: at a local its declaring body never makes owned, a closure may store a value, a
//!   runtime-managed value, `null` or a borrow
//! cites: 27.5
//! expect: run
//! output: 3
//!   ab3
//!   4
module Conf;
import System;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  public static method Main(): int
    var n := 0;
    var s := "";
    var f: () -> int := lambda() => 0;
    var g := lambda() => do
      n := n + 1;
      s := "ab" + n.ToString();
      var k := n + 1;
      f := lambda() => k;
    end;
    g(); g(); g();
    Console.WriteLine(n);
    Console.WriteLine(s);
    Console.WriteLine(f());
    return 0;
  end Main;
end Program;
