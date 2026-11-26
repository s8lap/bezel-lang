//! case: l4_8_9901
//! doc: stdlib
//! section: 4.8
//! title: a selector result computed over a Dictionary stays valid after the Dictionary is mutated
//! rule: Iteration over a `Dictionary<K, V>` — `for var entry in dict do ... end` — yields `DictionaryEntry<K,
//!   V>` values
//! cites: 4.8, 5
//! expect: run
//! output: 10
//!   3
//!   2
//!   1
//! notes: Harvested from the F4 review (r43-rev-c96-f4-ff, n12_key_into_closure_state). The Sum and Max results
//!   are ints taken before the Remove, so removing the entry whose key they read changes nothing already
//!   computed. Trace over abc=10, de=20: Sum of 2 * length = 6 + 4 = 10; Max of length = 3; after
//!   Remove("abc"): Sum of length = 2, Count = 1.
module Conf;

public class Program
  public static method Main()
    using var d := new Dictionary<string, int>();
    d.Add("abc", 10);
    d.Add("de", 20);
    var r := d.Sum(lambda(e) => e.Key.Length + e.Key.Length);
    Console.WriteLine(r);
    var m := d.Max(lambda(e) => e.Key.Length);
    _ := d.Remove("abc");
    Console.WriteLine(m);
    Console.WriteLine(d.Sum(lambda(e) => e.Key.Length));
    Console.WriteLine(d.Count);
  end Main;
end Program;
