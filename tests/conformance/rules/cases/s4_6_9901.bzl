//! case: s4_6_9901
//! doc: spec
//! section: 4.6
//! title: a key stored into a class field from a dictionary-entry parameter outlives the entry
//! rule: `string` is **runtime-managed**: its memory is reclaimed automatically.
//! cites: 28.9, 28.11
//! expect: run
//! stdout: 1780 xy199 xy199 20
//! notes: Harvested from the #9533 review (r43-rev-m231-9533, r2/probes/c13_keystore_outlives). A dictionary entry is a
//!   record value (stdlib DictionaryEntry) whose key is a runtime-managed string (4.6, 28.9): the key's memory is reclaimed automatically, so a key read out of the entry stays valid after the entry and the dictionary are gone. No closure is involved. Each of two PutKey calls per j returns the key length (2 + digits of j), so 1780 over 200; both fields end holding xy199; the junk key has 20 characters.
module Conf;

public class Program
  private _s: string := "";
  public static method PutKey(p: Program, fe: DictionaryEntry<string, int>): int
    p._s := fe.Key;
    return p._s.Length;
  end PutKey;
  public static method Main(): int
    var total := 0;
    var p := new Program();
    var q := new Program();
    for var j in 0 ..< 200 do
      var d := new Dictionary<string, int>();
      d.Add("xy" + j.ToString(), 9);
      var fe := d.First();
      total := total + PutKey(p, fe);
      total := total + PutKey(q, d.First());
    end for;
    var junk := new Dictionary<string, int>();
    junk.Add("zzzzzzzzzzzzzzzzzzzz", 1);
    var jf := junk.First();
    Console.WriteLine($"{total} {p._s} {q._s} {jf.Key.Length}");
    return 0;
  end Main;
end Program;
