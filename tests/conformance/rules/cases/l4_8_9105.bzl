//! case: l4_8_9105
//! doc: stdlib
//! section: 4.8
//! title: the entry form over an entry-keyed Dictionary whose value type is a record
//! rule: `Contains(entry)` is `true` iff the key is present **and** the stored value equals `entry.Value` under the type's standard equality; `Remove(entry)` removes only when both match, else returns `false` with no change.
//! cites: 4.8, 5.1
//! expect: run
//! output: True True
//! notes: Harvested from the #10196 review (rev-m113, probe rev_entry_form_record_value). Trace: the entry-shaped Contains is true (key present,
//!     stored value "v" equals "v"), and `e2 in k` is the same call.
module Conf;

public record R(x: int);

public class Program
  public static method Main()
    var d := new Dictionary<int, R>();
    d.Add(1, new R(2));
    var k := new Dictionary<DictionaryEntry<int, R>, string>();
    for var e in d do
      k.Add(e, "v");
    end for;
    for var e2 in k do
      Console.WriteLine($"{k.Contains(e2)} {e2 in k}");
    end for;
  end Main;
end Program;
