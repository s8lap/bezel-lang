//! case: s17_5_2432
//! doc: spec
//! section: 17.5
//! title: a DictionaryEntry whose value type differs from the dictionary's is refused as the in operand
//! rule: the left operand is admitted exactly when it is admissible as that call's argument under the
//!   ordinary conversion rules
//! cites: 17.5, 5.1
//! expect: reject
//! diagnostic: DictionaryEntry
//! issue: 10023
//! notes: Harvested from the rev-m40 (#10023) review (probe entry_mismatched_value_arg_rejected; written
//!   fresh from 17.5 (DictionaryEntry<int, long> does not convert to DictionaryEntry<int, int>, 5.1))
module Conf;
// trace: d is a Dictionary<int, int>; the operand is a DictionaryEntry<int, long>. 5.1 gives no conversion from it to DictionaryEntry<int, int> and no int-key Contains overload takes it: rejected. With a Dictionary<int, long> d it is legal.

public class Program
  public static method Main()
    var d := new Dictionary<int, int>();
    var e := new DictionaryEntry<int, long>(1, 10L);
    var r := e in d;
    Console.WriteLine(r);
  end Main;
end Program;
