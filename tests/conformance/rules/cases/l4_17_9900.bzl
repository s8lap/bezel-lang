//! case: l4_17_9900
//! doc: stdlib
//! section: 4.17
//! title: Sum and Max with a selector over a SortedDictionary and a Dictionary with string values
//! rule: public class SortedDictionary<K, V>: IReadOnlyCollection<DictionaryEntry<K, V>> where K: IComparable<K>
//! cites: 4.17, 4.8, 5
//! expect: run
//! output: 4
//!   3
//!   7
//!   6
//! notes: Harvested from the F4 review (r43-rev-c96-f4-ff, n11_sortedict_and_struct_val). Trace: a
//!   SortedDictionary with b=1 and aaa=2: key lengths 1 + 3 = 4, max 3. A Dictionary<int, string> with
//!   1=hello and 2=hi: value lengths 5 + 2 = 7; max of value length + key (6, 4) = 6.
module Conf;

public class Program
  public static method Main()
    using var d := new SortedDictionary<string, int>();
    d.Add("b", 1);
    d.Add("aaa", 2);
    Console.WriteLine(d.Sum(lambda(e) => e.Key.Length));
    Console.WriteLine(d.Max(lambda(e) => e.Key.Length));
    using var s := new Dictionary<int, string>();
    s.Add(1, "hello");
    s.Add(2, "hi");
    Console.WriteLine(s.Sum(lambda(e) => e.Value.Length));
    Console.WriteLine(s.Max(lambda(e) => e.Value.Length + e.Key));
  end Main;
end Program;
