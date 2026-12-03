//! case: l4_8_7805
//! doc: stdlib
//! section: 4.8
//! title: a user class passed to the one-argument Dictionary.Add is not a DictionaryEntry: rejected (#10209)
//! rule: The entry-shaped `ICollection<DictionaryEntry<K, V>>` forms
//! cites: 4.8, 5.1
//! expect: reject
//! diagnostic: convertible
module Conf;

public class Z end Z;

public class Program
  public static method Main(): int
    var d := new Dictionary<int, int>(); var z := new Z(); d.Add(z);
    return 0;
  end Main;
end Program;
