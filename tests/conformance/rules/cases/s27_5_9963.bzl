//! case: s27_5_9963
//! doc: spec
//! section: 27.5
//! title: a key returned from a dictionary-entry parameter outlives the entry and the dictionary
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! stdout: 1780 xy0 xy199 20
//! notes: Harvested from the #9533 review (r43-rev-m231-9533, r2/probes/c12_keyret_outlives). A dictionary entry is a
//!   record value (stdlib DictionaryEntry) whose key is a runtime-managed string; a closure that
//!   captures the entry parameter holds its key and value for the closure's own lifetime (27.5), and the
//!   runtime-managed key is discharged exactly once (28.9). Two keys per j are kept, each "xy" + j: lengths sum over j in 0..199 is 200 x 2 + (10 x 1 + 90 x 2 + 100 x 3) = 890, doubled 1780; the first kept key is xy0, the last (index 399) xy199; the junk key has 20 characters.
module Conf;

public class Program
  public static method KeyOf(fe: DictionaryEntry<string, int>): string
    return fe.Key;
  end KeyOf;
  public static method Main(): int
    var ks := new Array<string>();
    for var j in 0 ..< 200 do
      var d := new Dictionary<string, int>();
      d.Add("xy" + j.ToString(), 9);
      var fe := d.First();
      ks.Add(KeyOf(fe));
      ks.Add(KeyOf(d.First()));
    end for;
    var junk := new Dictionary<string, int>();
    junk.Add("zzzzzzzzzzzzzzzzzzzz", 1);
    var jf := junk.First();
    var s := 0;
    for var k in ks do
      s := s + k.Length;
    end for;
    Console.WriteLine($"{s} {ks[0]} {ks[399]} {jf.Key.Length}");
    return 0;
  end Main;
end Program;
