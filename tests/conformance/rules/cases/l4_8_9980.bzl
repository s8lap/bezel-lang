//! case: l4_8_9980
//! doc: stdlib
//! section: 4.8
//! title: the entry-shaped Add, Contains and Remove on a Dictionary take a DictionaryEntry
//! rule: `Add(entry)` is `Add(entry.Key, entry.Value)` — `ArgumentException` on a present key;
//!   `Contains(entry)` is `true` iff the key is present **and** the stored value equals `entry.Value`
//!   under the type's standard equality; `Remove(entry)` removes only when both match, else returns
//!   `false` with no change.
//! cites: 4.8, 5.1
//! expect: run
//! output: True
//!   True
//!   0
//! issue: 9975
//! notes: Harvested from the #9975 review (rev-c16m16m25, probe b_entry_admitting): the entry-typed
//!   argument forms stay admitted beside the rejected entry-to-primitive conversions.
module Conf;
// trace: Add(e) adds key "b" with value 2 to the empty dictionary; Contains(e) is true because the key
// trace: is present with an equal value; Remove(e) removes it (both match) and returns true; Count is 0

public class Program
  public static method Main()
    var d := new Dictionary<string, int>();
    var e := new DictionaryEntry<string, int>("b", 2);
    d.Add(e);
    Console.WriteLine(d.Contains(e));
    Console.WriteLine(d.Remove(e));
    Console.WriteLine(d.Count);
  end Main;
end Program;
