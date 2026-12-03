//! case: l4_8_7802
//! doc: stdlib
//! section: 4.8
//! title: Dictionary.Add(entry) with a nullable value type copies the entry (#10209)
//! rule: `Add(entry)` is `Add(entry.Key, entry.Value)`
//! cites: 4.8
//! expect: run
//! stdout: 1
module Conf;

public class Program
  public static method Main(): int
    var s := new Dictionary<int, string?>(); s.Add(1, null);
    var d := new Dictionary<int, string?>();
    for var e in s do d.Add(e); end for;
    Console.WriteLine(d.Count);
    return 0;
  end Main;
end Program;
