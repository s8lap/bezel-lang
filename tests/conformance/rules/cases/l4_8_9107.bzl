//! case: l4_8_9107
//! doc: stdlib
//! section: 4.8
//! title: an entry whose value type differs from the receiver's is refused by the entry-shaped Contains
//! rule: `Contains(entry)` is `true` iff the key is present **and** the stored value equals `entry.Value` under the type's standard equality; `Remove(entry)` removes only when both match, else returns `false` with no change.
//! cites: 4.8, 5.1, 12.9
//! expect: reject
//! diagnostic: not implicitly convertible
//! notes: Harvested from the #10196 review (rev-m113, probe rev_mismatched_entry_still_refused, trimmed to one call site). `e` is a
//!     DictionaryEntry<int, string>; k's KEY is DictionaryEntry<int, int> and its element type DictionaryEntry<DictionaryEntry<int, int>, string>.
//!     Neither the keyed Contains(key: K) nor the entry-shaped Contains accepts it (§5.1 identity, §12.9 invariance).
module Conf;

public class Program
  public static method Main()
    var d := new Dictionary<int, string>();
    d.Add(1, "a");
    var k := new Dictionary<DictionaryEntry<int, int>, string>();
    for var e in d do
      Console.WriteLine($"{k.Contains(e)}");
    end for;
  end Main;
end Program;
