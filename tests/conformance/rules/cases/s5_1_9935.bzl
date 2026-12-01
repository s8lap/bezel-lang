//! case: s5_1_9935
//! doc: spec
//! section: 5.1
//! title: a drained dictionary entry converts to Object and to IDisposable and is read through Key and Value
//! rule: reference types (classes including the heap arrays, interfaces, `string`, function
//!   types) directly
//! cites: 5.1, 11.2, 28.2
//! expect: run
//! output: a
//!   7
//! issue: 9986
//! notes: Admitting twin of s5_1_9933 and s5_1_9934 (harvested from the #9986 review, rev-c16m16m25,
//!   probe c_drained_admitting). DrainedEntry<K, V> is a class that conforms to IDisposable by
//!   declaration (stdlib 4.9), so the class-to-Object and class-to-interface rows both admit it.
module Conf;
// trace: e is a DrainedEntry<string, R>; `var o: Object := e` is the class-to-Object row and
// trace: `var i: IDisposable := e` the class-to-implemented-interface row (5.1); Key is "a" and
// trace: Value.Id is 7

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
      var o: Object := e;
      var i: IDisposable := e;
      Console.WriteLine(e.Key);
      Console.WriteLine(e.Value.Id);
    end for;
  end Main;
end Program;
