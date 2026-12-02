//! case: l4_8_2210
//! doc: stdlib
//! section: 4.8
//! title: a Dictionary keyed by DictionaryEntry<int, int> answers Contains, in and ContainsKey by key
//! rule: alias for ContainsKey;
//! cites: 4.8, 5.1, 17.5
//! expect: run
//! output: True True True
//!   True True True
//!   False False
//!   2
//! issue: 10163
module Conf;

public class C
  public static method Main(): int
    var d := new Dictionary<int, int>(); d.Add(1, 2); d.Add(3, 4);
    var k := new Dictionary<DictionaryEntry<int, int>, string>();
    for var e in d do k.Add(e, "v"); end for;
    for var e in d do Console.WriteLine($"{k.Contains(e)} {e in k} {k.ContainsKey(e)}"); end for;
    var o := new Dictionary<int, int>(); o.Add(1, 99);
    for var e in o do Console.WriteLine($"{k.Contains(e)} {e in k}"); end for;
    Console.WriteLine(k.Count);
    return 0;
  end Main;
end C;
