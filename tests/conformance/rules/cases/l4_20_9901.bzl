//! case: l4_20_9901
//! doc: stdlib
//! section: 4.20
//! title: a Counter whose key type is a DictionaryEntry admits an entry operand at Contains and CountOf
//! rule: public method Contains(key: K): bool;               // distinguishes present-at-zero
//! cites: 4.20, 5.1, 17.5
//! expect: run
//! output: True 1
//! issue: 10083
//! notes: Harvested by R44 h09 from the m56a review probe; verdict traced from the cited sentence.
module Conf;
// trace: Counter<DictionaryEntry<string, int>> has K = DictionaryEntry<string, int>, so Contains(key: K) takes an entry exactly (identity, 5.1). The loop increments the entry once and prints Contains(e) True and CountOf(e) 1. Output True 1.

public class C
  public static method Main(): int
    var d := new Dictionary<string, int>(); d.Add("a", 2);
    var c := new Counter<DictionaryEntry<string, int>>();
    for var e in d do c.Increment(e); Console.WriteLine($"{c.Contains(e)} {c.CountOf(e)}"); end for;
    return 0;
  end Main;
end C;
