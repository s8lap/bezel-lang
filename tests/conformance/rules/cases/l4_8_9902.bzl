//! case: l4_8_9902
//! doc: stdlib
//! section: 4.8
//! title: Sum and Max with a selector over a growing string-keyed Dictionary and Counter, 300 iterations
//! rule: Iteration over a `Dictionary<K, V>` — `for var entry in dict do ... end` — yields `DictionaryEntry<K,
//!   V>` values
//! cites: 4.8, 4.20, 5
//! expect: run
//! stdout: 4802212
//! notes: Harvested from the F4 review (r43-rev-c96-f4-ff, n06_loop300; the loop is the leak/double-free oracle
//!   for the string-key snapshot of #9463, run at 300 iterations). The expected total was recomputed
//!   independently with a Python model of the selectors: each iteration i adds the sum of key lengths over d
//!   (keys key0..key<i>), the max of key length + value over d, the sum of key length + count over t (keys
//!   k0..k16 with their running counts), and the max key length over t. The total over i = 0..299 is 4802212.
module Conf;

public class Program
  public static method Main()
    using var d := new Dictionary<string, int>();
    using var t := new Counter<string>();
    var total := 0;
    var i := 0;
    while i < 300 do
      d.Add("key" + i.ToString(), i);
      t.Increment("k" + (i mod 17).ToString(), i);
      total += d.Sum(lambda(e) => e.Key.Length);
      total += d.Max(lambda(e) => e.Key.Length + e.Value);
      total += t.Sum(lambda(e) => e.Key.Length + e.Value);
      total += t.Max(lambda(e) => e.Key.Length);
      i += 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
