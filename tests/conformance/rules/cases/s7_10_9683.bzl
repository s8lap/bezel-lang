//! case: s7_10_9683
//! doc: spec
//! section: 7.10
//! title: a non-generic class property of type string? over a null field yields null
//! rule: `T?` always means "the nullable form of T," regardless of constraint.
//! cites: 7.10, 7.1
//! expect: run
//! output: null
//! issue: 9603
//! notes: Non-generic twin of the first #9603 row: the same shape with the type parameter replaced by
//!   string. Harvested from the #9603 review (rev-m11m14).
module Conf;

public class W
  public V: string?;
  public constructor() V := null; end constructor;
  public property EP: string? => V;
end W;

public class Program
  public static method Main(): int
    using var w := new W();
    var x := w.EP;
    if x = null then Console.WriteLine("null"); else Console.WriteLine("set"); end if;
    return 0;
  end Main;
end Program;
