//! case: s9_5_9980
//! doc: spec
//! section: 9.5
//! title: a with over a DictionaryEntry value leaves the original entry unchanged across 200 copies
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged.
//! cites: 9.5, 9.1
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9445 review (r43-rev-m175-9445, probe p1d). `DictionaryEntry<K, V>` is a stdlib
//!   record (stdlib 4.8). The copy carries Value 2, the original keeps 1: 3 per pass, 600. The key is a
//!   string literal (a runtime-managed copy), not a freshly built string.
module Conf;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var d := new DictionaryEntry<string, int>("k", 1);
      var e := d with(Value := 2);
      total := total + e.Value + d.Value;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
