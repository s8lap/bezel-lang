//! case: l4_8_9900
//! doc: stdlib
//! section: 4.8
//! title: Sum and Max with a selector over the entries of a string-keyed Dictionary read the key and the value
//! rule: Iteration over a `Dictionary<K, V>` — `for var entry in dict do ... end` — yields `DictionaryEntry<K,
//!   V>` values
//! cites: 4.8, 5
//! expect: run
//! output: 10
//!   5
//!   45
//!   18
//!   35
//! notes: Harvested from the F4 review (r43-rev-c96-f4-ff, n01_sum_max_key_value; #9463 held the string keys alive
//!   across the selector). A Dictionary iterates as DictionaryEntry<K, V> (4.8), so stdlib 5's Sum and Max
//!   apply with `e.Key` and `e.Value`. Trace over abc=10, de=20, fghij=5: key lengths 3 + 2 + 5 = 10; max key
//!   length 5; length + value (13 + 22 + 10) = 45; max of value - length (7, 18, 0) = 18; values 10 + 20 + 5
//!   = 35.
module Conf;

public class Program
  public static method Main()
    using var d := new Dictionary<string, int>();
    d.Add("abc", 10);
    d.Add("de", 20);
    d.Add("fghij", 5);
    Console.WriteLine(d.Sum(lambda(e) => e.Key.Length));
    Console.WriteLine(d.Max(lambda(e) => e.Key.Length));
    Console.WriteLine(d.Sum(lambda(e) => e.Key.Length + e.Value));
    Console.WriteLine(d.Max(lambda(e) => e.Value - e.Key.Length));
    Console.WriteLine(d.Sum(lambda(e) => e.Value));
  end Main;
end Program;
