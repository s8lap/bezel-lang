//! case: s36_6_6404
//! doc: spec
//! section: 36.6
//! title: a function value whose return type is an owning collection without `owned` lends it
//! rule: Only an `owned` return, a task or an iterable announces ownership
//! cites: 36.6, 27.6
//! expect: run
//! output: 2
//!   2
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public class Program
  public static method Main()
    using var items := new OwningArray<R>();
    items.Add(new R(1));
    var all: () -> OwningArray<R> := lambda() => items;
    var first := all();
    first.Add(new R(2));
    Console.WriteLine(first.Count);
    Console.WriteLine(items.Count);
  end Main;
end Program;
