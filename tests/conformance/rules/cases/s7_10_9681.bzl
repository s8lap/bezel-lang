//! case: s7_10_9681
//! doc: spec
//! section: 7.10
//! title: a generic class property of type T? over a null T? field yields null at int
//! rule: `T?` always means "the nullable form of T," regardless of constraint.
//! cites: 7.10, 7.1
//! expect: run
//! output: null
//! issue: 9603
//! notes: T? at T = int is int?, the field holds null, and the expression-bodied property returns that
//!   null. Harvested from the #9603 review (rev-m11m14). The reported defect (a
//!   NullReferenceException) is visible only in checked disposal mode, which the corpus does not run,
//!   so this row is a spec-decided control, not the fix's fail-without.
module Conf;

public class W<T>
  public V: T?;
  public constructor() V := null; end constructor;
  public property EP: T? => V;
end W;

public class Program
  public static method Main(): int
    using var w := new W<int>();
    var x := w.EP;
    if x = null then Console.WriteLine("null"); else Console.WriteLine("set"); end if;
    return 0;
  end Main;
end Program;
