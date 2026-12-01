//! case: s17_5_2430
//! doc: spec
//! section: 17.5
//! title: a DictionaryEntry operand of in inside a generic method over Dictionary<K, V>
//! rule: `x in collection` evaluates to `true` if `collection.Contains(x)` is true.
//! cites: 17.5, 14.1
//! expect: run
//! output: True
//!   False
//! issue: 10023
//! notes: Harvested from the rev-m40 (#10023) review (probe entry_in_generic_method, reduced to single-
//!   entry dictionaries; written fresh from 17.5)
module Conf;
// trace: Has<K, V>(d, e) is e in d, i.e. d.Contains(e). d = {a: 1}. o = {a: 1}: its entry is present with an equal value: True. o2 = {a: 2}: the value differs: False.

public class Program
  public static method Has<K, V>(d: Dictionary<K, V>, e: DictionaryEntry<K, V>): bool
    where K: hashable
    return e in d;
  end Has;

  public static method Main()
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    var o := new Dictionary<string, int>();
    o["a"] := 1;
    var o2 := new Dictionary<string, int>();
    o2["a"] := 2;
    for var e in o do
      Console.WriteLine(Has(d, e));
    end for;
    for var e in o2 do
      Console.WriteLine(Has(d, e));
    end for;
  end Main;
end Program;
