//! case: s5_1_9934
//! doc: spec
//! section: 5.1
//! title: a drained dictionary entry (a class) does not implicitly convert at a string parameter
//! rule: A value of one type implicitly converts to another when no programmer-visible information is
//!   lost
//! cites: 5.1, 28.5
//! expect: reject
//! diagnostic: implicitly
//! issue: 9986
//! notes: Harvested from the #9986 review (rev-c16m16m25). The argument position of the same conversion
//!   as s5_1_9933, here to string: DrainedEntry<string, R> is a class and no row of 5.1 converts a
//!   class to string. Admitting twin: s5_1_9935.
module Conf;
// trace: Show declares s: string; the argument e is a DrainedEntry<string, R> class instance, and 5.1
// trace: converts a class only to its bases, Object and its interfaces, so the call is rejected

public class R
  public Id: int;
  public constructor(id: int)
    this.Id := id;
  end constructor;
end R;

public class Program
  static method Show(s: string)
    Console.WriteLine(s);
  end Show;

  public static method Main()
    using var d := new OwningDictionary<string, R>();
    d["a"] := new R(7);
    for var entry in d.Drain() do
      using var e := move entry;
      Show(e);
    end for;
  end Main;
end Program;
