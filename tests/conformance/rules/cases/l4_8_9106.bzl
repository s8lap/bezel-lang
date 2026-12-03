//! case: l4_8_9106
//! doc: stdlib
//! section: 4.8
//! title: the entry form with generic K and V and an entry-keyed receiver in a generic class
//! rule: `Contains(entry)` is `true` iff the key is present **and** the stored value equals `entry.Value` under the type's standard equality; `Remove(entry)` removes only when both match, else returns `false` with no change.
//! cites: 4.8, 5.1
//! expect: run
//! output: True True
//!   True
//! notes: Harvested from the #10196 review (rev-m113, probe rev_entry_form_generic_receiver, trimmed to the two calls that run). Trace: F prints
//!     "True True" for the single entry; G is Contains(e) and (e in d) on the entry taken from d itself (value 2 equals 2), so "True".
module Conf;

public class H<T>
  public static method F(d: Dictionary<int, int>, k: Dictionary<DictionaryEntry<int, int>, T>, v: T)
    for var e in d do
      k.Add(e, v);
    end for;
    for var e2 in k do
      Console.WriteLine($"{k.Contains(e2)} {e2 in k}");
    end for;
  end F;

  public static method G<K, V>(d: Dictionary<K, V>, e: DictionaryEntry<K, V>): bool
    return d.Contains(e) and (e in d);
  end G;
end H;

public class Program
  public static method Main()
    var d := new Dictionary<int, int>();
    d.Add(1, 2);
    var k := new Dictionary<DictionaryEntry<int, int>, string>();
    H<string>.F(d, k, "v");
    for var e in d do
      Console.WriteLine($"{H<int>.G(d, e)}");
    end for;
  end Main;
end Program;
