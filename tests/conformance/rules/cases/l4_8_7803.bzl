//! case: l4_8_7803
//! doc: stdlib
//! section: 4.8
//! title: Dictionary.Add(entry) in a generic class over K, V copies the entry (#10209)
//! rule: `Add(entry)` is `Add(entry.Key, entry.Value)`
//! cites: 4.8
//! expect: run
//! stdout: 1
module Conf;

public class Box<K, V> where K: hashable
  public static method Copy(s: Dictionary<K, V>, d: Dictionary<K, V>)
    for var e in s do d.Add(e); end for;
  end Copy;
end Box;

public class Program
  public static method Main(): int
    var s := new Dictionary<int, int>(); s.Add(1, 2);
    var d := new Dictionary<int, int>();
    Box<int, int>.Copy(s, d);
    Console.WriteLine(d.Count);
    return 0;
  end Main;
end Program;
