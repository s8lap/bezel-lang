//! case: l4_20_0009
//! doc: stdlib
//! section: 4.20
//! title: a Counter keyed by DictionaryEntry<int, int> answers Contains, CountOf, in and Remove by key
//! rule: public method Contains(key: K): bool;
//! cites: 4.20, 5.1, 17.5
//! expect: run
//! output: True 2 True
//!   True 2 True
//!   False 0 False False
//!   True
//!   True
//!   0
//! issue: 10163
module Conf;

public class C
  public static method Main(): int
    var d := new Dictionary<int, int>(); d.Add(1, 2); d.Add(3, 4);
    var c := new Counter<DictionaryEntry<int, int>>();
    for var e in d do c.Increment(e); c.Increment(e); end for;
    for var e in d do Console.WriteLine($"{c.Contains(e)} {c.CountOf(e)} {e in c}"); end for;
    var o := new Dictionary<int, int>(); o.Add(1, 99);
    for var e in o do Console.WriteLine($"{c.Contains(e)} {c.CountOf(e)} {e in c} {c.Remove(e)}"); end for;
    for var e in d do Console.WriteLine(c.Remove(e)); end for;
    Console.WriteLine(c.Count);
    return 0;
  end Main;
end C;
