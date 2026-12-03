//! case: l4_8_9103
//! doc: stdlib
//! section: 4.8
//! title: the one-argument Add of a KEY is rejected at a Dictionary whose KEY is itself an entry
//! rule: `Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>`'s `Add(item: DictionaryEntry<K, V>)` beside `Add(key: K, value: V)`
//! cites: 4.8, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! notes: Harvested from the #10196 review (rev-m113; the producer's l4_8_9102). The only one-argument Add is the entry-shaped
//!     `Add(item: DictionaryEntry<K, V>)` with K = DictionaryEntry<int, int>, V = string; the argument is a DictionaryEntry<int, int> (a KEY), not
//!     the receiver's element type, so §5.1's closed table refuses it. The twin is l4_8_9104.
module Conf;

public class Program
  public static method Main()
    var d := new Dictionary<int, int>();
    d.Add(1, 2);
    var k := new Dictionary<DictionaryEntry<int, int>, string>();
    for var key in d do
      k.Add(key);
    end for;
  end Main;
end Program;
