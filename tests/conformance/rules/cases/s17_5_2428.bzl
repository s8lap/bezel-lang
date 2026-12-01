//! case: s17_5_2428
//! doc: spec
//! section: 17.5
//! title: a DictionaryEntry operand of in is true only when the key is present with an equal stored value
//! rule: `x in collection` evaluates to `true` if `collection.Contains(x)` is true.
//! cites: 17.5
//! expect: run
//! output: True
//!   False
//!   False
//!   True
//! issue: 10023
//! notes: Harvested from the rev-m40 (#10023) review (probe entry_value_mismatch_false, trimmed to
//!   constructed entries (no iteration order); written fresh from 17.5 and stdlib 4.8
//!   (Contains(entry) is true iff the key is present and the stored value equals entry.Value))
module Conf;
// trace: d = {1: 10, 2: 20}. (2, 20): key present, value equal: True. (2, 99): key present, value differs: False. (3, 30): key absent: False. (1, 10): True.

public class Program
  public static method Main()
    var d := new Dictionary<int, int>();
    d[1] := 10;
    d[2] := 20;
    var hit := new DictionaryEntry<int, int>(2, 20);
    var wrongValue := new DictionaryEntry<int, int>(2, 99);
    var noKey := new DictionaryEntry<int, int>(3, 30);
    var first := new DictionaryEntry<int, int>(1, 10);
    Console.WriteLine(hit in d);
    Console.WriteLine(wrongValue in d);
    Console.WriteLine(noKey in d);
    Console.WriteLine(first in d);
  end Main;
end Program;
