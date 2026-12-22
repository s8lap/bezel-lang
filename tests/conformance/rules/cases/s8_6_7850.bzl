//! case: s8_6_7850
//! doc: spec
//! section: 8.6
//! title: a dictionary entry bound to an Object local is boxed as its entry type
//! rule: When a value type is used where `Object` (or an interface implemented by the value type)
//!   is expected, the value is boxed
//! cites: 8.6, 12.7
//! expect: run
//! output: True
//!   False
//!   DictionaryEntry(Key: 7, Value: 9)
//! issue: 10030
//! notes: Harvested from the rv-10030 review (probe a0).
module Conf;
import System;
import System.Collections;

public class Program
  public static method Main(): int
    var d := new Dictionary<int, int>(); d.Add(7, 9);
    for var e in d do
      var o: Object := e;
      Console.WriteLine(o is DictionaryEntry<int, int>);
      Console.WriteLine(o is int);
      Console.WriteLine(o);
    end for;
    return 0;
  end Main;
end Program;
