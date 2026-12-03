//! case: l4_8_9104
//! doc: stdlib
//! section: 4.8
//! title: the keyed two-argument Add stays admitted over a Dictionary whose KEY is itself an entry
//! rule: `Add(entry)` is `Add(entry.Key, entry.Value)`
//! cites: 4.8, 5.1
//! expect: run
//! output: 1
//! notes: Harvested from the #10196 review (rev-m113; the producer's l4_8_9103): the admitting twin of l4_8_9103, differing by the second argument.
//!     Trace: one entry of d, added once, so Count is 1.
module Conf;

public class Program
  public static method Main()
    var d := new Dictionary<int, int>();
    d.Add(1, 2);
    var k := new Dictionary<DictionaryEntry<int, int>, string>();
    for var key in d do
      k.Add(key, "w");
    end for;
    Console.WriteLine(k.Count);
  end Main;
end Program;
