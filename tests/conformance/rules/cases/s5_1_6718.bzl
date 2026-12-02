//! case: s5_1_6718
//! doc: spec
//! section: 5.1
//! title: on a Dictionary keyed by DictionaryEntry<int, int>, an entry of another type is rejected
//! rule: **Reference conversions.** The following conversions are implicit
//! cites: 5.1, 4.8, 17.5
//! expect: reject
//! diagnostic: implicit
module Conf;

public class C
  public static method Main(): int
    var d := new Dictionary<int, int>(); d.Add(1, 2);
    var k := new Dictionary<DictionaryEntry<int, int>, string>();
    for var e in d do k.Add(e, "v"); end for;
    var o := new Dictionary<int, string>(); o.Add(1, "x");
    for var e in o do Console.WriteLine($"{k.Contains(e)} {e in k}"); end for;
    return 0;
  end Main;
end C;
