//! case: s9_5_9982
//! doc: spec
//! section: 9.5
//! title: a with over the entry a Dictionary iteration yields leaves the dictionary's entry unchanged
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged.
//! cites: 9.5, 9.1
//! expect: run
//! stdout: a51
//! notes: Harvested from the #9445 review (r43-rev-m175-9445, probe p7). Iterating a Dictionary yields
//!   `DictionaryEntry<K, V>` values (stdlib 4.8). The copy has Value 5 and the iterated entry still has
//!   1: prints a, 5, 1.
module Conf;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    var m := new Dictionary<string, int>();
    m.Add("a", 1);
    for var e in m do
      var g := e with(Value := 5);
      Console.WriteLine(g.Key + g.Value.ToString() + e.Value.ToString());
    end for;
    return 0;
  end Main;
end Program;
