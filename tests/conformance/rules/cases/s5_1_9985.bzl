//! case: s5_1_9985
//! doc: spec
//! section: 5.1
//! title: an int is not converted to a TimeSpan key of a DictionaryEntry
//! rule: | `int` | `long`, `float`, `double`, `decimal` |
//! cites: 5.1
//! expect: reject
//! diagnostic: TimeSpan
//! notes: stdlib §4.8. r49-10914 candidate dictionary_entry_timespan_refused.
module Conf;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var e := new DictionaryEntry<TimeSpan, int>(5, 1);
    Console.WriteLine(e.Key.Ticks);
    return 0;
  end Main;
end Program;
