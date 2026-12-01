//! case: s7_10_9682
//! doc: spec
//! section: 7.10
//! title: a generic class property of type T? over a set T? field yields the value at string
//! rule: `T?` always means "the nullable form of T," regardless of constraint.
//! cites: 7.10, 7.1
//! expect: run
//! output: abc
//! issue: 9603
//! notes: Companion of the previous case on the set side: T? at T = string is string?, holding "abc".
//!   Harvested from the #9603 review (rev-m11m14).
module Conf;

public class W<T>
  public V: T?;
  public constructor(x: T?) V := x; end constructor;
  public property EP: T? => V;
end W;

public class Program
  public static method Main(): int
    using var w := new W<string>("abc");
    var x := w.EP;
    if x = null then Console.WriteLine("null"); else Console.WriteLine(x); end if;
    return 0;
  end Main;
end Program;
