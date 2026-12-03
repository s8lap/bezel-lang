//! case: l4_8_7801
//! doc: stdlib
//! section: 4.8
//! title: Dictionary.Add(entry) over an entry yielded by iterating another dictionary adds its key and value
//! rule: `Add(entry)` is `Add(entry.Key, entry.Value)`
//! cites: 4.8
//! expect: run
//! stdout: 1
module Conf;

public class Program
  public static method Main(): int
    var s := new Dictionary<int, int>(); s.Add(1, 2);
    var d := new Dictionary<int, int>();
    for var e in s do d.Add(e); end for;
    Console.WriteLine(d.Count);
    return 0;
  end Main;
end Program;
