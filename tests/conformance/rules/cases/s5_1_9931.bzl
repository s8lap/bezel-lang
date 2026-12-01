//! case: s5_1_9931
//! doc: spec
//! section: 5.1
//! title: a Dictionary entry (a record) does not implicitly convert at an int parameter
//! rule: A value of one type implicitly converts to another when no programmer-visible information is
//!   lost
//! cites: 5.1, 21.4
//! expect: reject
//! diagnostic: implicitly
//! issue: 9975
//! notes: Harvested from the #9975 review (rev-c16m16m25). The argument position of the same
//!   conversion as s5_1_9930: a DictionaryEntry<string, int> passed where an int parameter is
//!   declared. Admitting twin: s5_1_9932.
module Conf;
// trace: Take declares n: int; the argument e is a DictionaryEntry<string, int> record, and 5.1 has no
// trace: record-to-int conversion, so the call is rejected

public class Program
  static method Take(n: int): int
    return n;
  end Take;

  public static method Main()
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    for var e in d do
      Console.WriteLine(Take(e));
    end for;
  end Main;
end Program;
