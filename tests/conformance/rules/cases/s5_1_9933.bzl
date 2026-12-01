//! case: s5_1_9933
//! doc: spec
//! section: 5.1
//! title: a drained dictionary entry (a class) does not implicitly convert to an int local
//! rule: A value of one type implicitly converts to another when no programmer-visible information is
//!   lost
//! cites: 5.1, 28.5
//! expect: reject
//! diagnostic: implicitly
//! issue: 9986
//! notes: Harvested from the #9986 review (rev-c16m16m25). DrainedEntry<K, V> is a class (stdlib 4.9),
//!   and 5.1 gives a class conversions only to its base classes, Object and the interfaces it
//!   implements: none reaches int. The binding `using var e := move entry` is the stdlib 4.9
//!   adoption form, so the conversion is the only error ground. Admitting twin: s5_1_9935.
module Conf;
// trace: d.Drain() yields owned DrainedEntry<string, R> values; `using var e := move entry` adopts the
// trace: iteration variable (stdlib 4.9); `var n: int := e` converts a class to int, which no row of
// trace: 5.1 gives, so it is rejected

public class R
  public Id: int;
  public constructor(id: int)
    this.Id := id;
  end constructor;
end R;

public class Program
  public static method Main()
    using var d := new OwningDictionary<string, R>();
    d["a"] := new R(7);
    for var entry in d.Drain() do
      using var e := move entry;
      var n: int := e;
      Console.WriteLine(n);
    end for;
  end Main;
end Program;
