//! case: s17_5_2431
//! doc: spec
//! section: 17.5
//! title: a DictionaryEntry whose key type differs from the dictionary's key type is refused as the in operand
//! rule: the left operand is admitted exactly when it is admissible as that call's argument under the
//!   ordinary conversion rules
//! cites: 17.5, 5.1
//! expect: reject
//! diagnostic: DictionaryEntry
//! issue: 10023
//! notes: Harvested from the rev-m40 (#10023) review (probe entry_mismatched_key_arg_rejected; written
//!   fresh from 17.5 (DictionaryEntry<int, int> does not convert to DictionaryEntry<long, int>, 5.1))
module Conf;
// trace: d is a Dictionary<long, int>, so Contains takes a long key or a DictionaryEntry<long, int>. The operand is a DictionaryEntry<int, int>, to which 5.1 gives no conversion: rejected. With a Dictionary<int, int> d it is legal.

public class Program
  public static method Main()
    var d := new Dictionary<long, int>();
    var e := new DictionaryEntry<int, int>(1, 10);
    var r := e in d;
    Console.WriteLine(r);
  end Main;
end Program;
