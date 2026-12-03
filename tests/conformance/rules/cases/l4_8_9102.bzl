//! case: l4_8_9102
//! doc: stdlib
//! section: 4.8
//! title: the entry-shaped Contains, Remove and `in` over a Dictionary whose KEY is itself an entry
//! rule: `Contains(entry)` is `true` iff the key is present **and** the stored value equals `entry.Value` under the type's standard equality; `Remove(entry)` removes only when both match, else returns `false` with no change.
//! cites: 4.8, 5.1
//! expect: run
//! output: True True
//!   True True False 0
//! notes: Harvested from the #10196 review (rev-m113; the producer's l4_8_9101, renumbered because that id is taken). Trace: k holds one entry (key
//!     entry (1,2) -> "v"); the entry-shaped Contains is true (key present, value "v" equals "v"), and `e2 in k` is Contains (spec §17.5), so
//!     the first line is "True True". k2 holds the same key and value, so k.Contains(e2) is true, k.Remove(e2) removes and returns true, the
//!     next Contains is false and Count is 0.
module Conf;

public class Program
  public static method Main()
    var d := new Dictionary<int, int>();
    d.Add(1, 2);
    var k := new Dictionary<DictionaryEntry<int, int>, string>();
    for var e in d do
      k.Add(e, "v");
    end for;
    for var e2 in k do
      Console.WriteLine($"{k.Contains(e2)} {e2 in k}");
    end for;
    var k2 := new Dictionary<DictionaryEntry<int, int>, string>();
    for var e in d do
      k2.Add(e, "v");
    end for;
    for var e2 in k2 do
      Console.WriteLine($"{k.Contains(e2)} {k.Remove(e2)} {k.Contains(e2)} {k.Count}");
    end for;
  end Main;
end Program;
