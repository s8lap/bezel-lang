//! case: l4_20_9900
//! doc: stdlib
//! section: 4.20
//! title: Sum and Max with a selector over a string-keyed Counter follow Increment, Remove and Clear
//! rule: `Counter<K>` implements `IEnumerable<DictionaryEntry<K, int>>`
//! cites: 4.20, 5
//! expect: run
//! output: 21
//!   10
//!   11
//!   6
//!   18
//!   0
//! notes: Harvested from the F4 review (r43-rev-c96-f4-ff, n02_counter_add_remove; the Remove result is discarded
//!   with `_ :=`, which the review asks for). A Counter<K> is an IEnumerable of DictionaryEntry<K, int>, key
//!   then count. Trace: abc=2 (two Increments), de=5, fghij=1: Sum of length * count = 6 + 10 + 5 = 21; Max =
//!   10. After Remove("de"): Sum = 6 + 5 = 11; Max of length + count (5, 6) = 6. Then de=1 and zzzzzzzz=3 are
//!   added: Sum of key lengths = 3 + 5 + 2 + 8 = 18. After Clear: 0.
module Conf;

public class Program
  public static method Main()
    using var t := new Counter<string>();
    t.Increment("abc");
    t.Increment("de", 5);
    t.Increment("fghij");
    t.Increment("abc");
    Console.WriteLine(t.Sum(lambda(e) => e.Key.Length * e.Value));
    Console.WriteLine(t.Max(lambda(e) => e.Key.Length * e.Value));
    _ := t.Remove("de");
    Console.WriteLine(t.Sum(lambda(e) => e.Key.Length * e.Value));
    Console.WriteLine(t.Max(lambda(e) => e.Key.Length + e.Value));
    t.Increment("de");
    t.Increment("zzzzzzzz", 3);
    Console.WriteLine(t.Sum(lambda(e) => e.Key.Length));
    t.Clear();
    Console.WriteLine(t.Sum(lambda(e) => e.Key.Length));
  end Main;
end Program;
