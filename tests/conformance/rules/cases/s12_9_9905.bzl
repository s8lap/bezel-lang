//! case: s12_9_9905
//! doc: spec
//! section: 12.9
//! title: Concat refuses a Dictionary<string,long> argument on a Dictionary<string,int> receiver
//! rule: For value-typed T, the only legal assignment of `IEnumerable<T>` is to `IEnumerable<T>` itself or to
//!   `Object`.
//! cites: 12.9, 4.8, 5
//! expect: reject
//! diagnostic: the argument to `Concat` has element type
//! notes: Harvested from the #9451 review (r43-rev-m176-9451, d08_dict_diff_val). A Dictionary<K, V> is an
//!   IEnumerable of DictionaryEntry<K, V>, a record (4.8), so T is DictionaryEntry<string, int> and the
//!   argument's element DictionaryEntry<string, long> is a different value type: 12.9 allows no assignment
//!   but to itself. Accepting twin: l5_9921.
module Conf;

public class Program
  public static method Main()
    var d := new Dictionary<string, int>();
    var e := new Dictionary<string, long>();
    Console.WriteLine(d.Concat(e).Count());
  end Main;
end Program;
