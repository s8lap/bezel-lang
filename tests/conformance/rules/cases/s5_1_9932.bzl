//! case: s5_1_9932
//! doc: spec
//! section: 5.1
//! title: a Dictionary entry converts to Object and copies into an entry-typed local
//! rule: value types (primitives, records, enums, choices, non-owning inline arrays, the unit type) by
//!   boxing
//! cites: 5.1, 8.6, 21.4
//! expect: run
//! output: a
//!   1
//! issue: 9975
//! notes: Admitting twin of s5_1_9930 and s5_1_9931 (harvested from the #9975 review,
//!   rev-c16m16m25, probe b_entry_admitting). The entry is a record (stdlib 4.8), so it converts to
//!   Object by boxing and to its own type by identity; `.Key` and `.Value` read it.
module Conf;
// trace: e is a DictionaryEntry<string, int>; `var o: Object := e` boxes the record (5.1 any type to
// trace: Object); e2 and e3 are identity copies; e3.Key is "a", e3.Value is 1

public class Program
  public static method Main()
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    for var e in d do
      var o: Object := e;
      var e2 := e;
      var e3: DictionaryEntry<string, int> := e2;
      Console.WriteLine(e3.Key);
      Console.WriteLine(e3.Value);
    end for;
  end Main;
end Program;
