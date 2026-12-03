//! case: l4_8_7804
//! doc: stdlib
//! section: 4.8
//! title: Dictionary.Add(entry) with a user record key copies the entry (#10209)
//! rule: `Add(entry)` is `Add(entry.Key, entry.Value)`
//! cites: 4.8
//! expect: run
//! stdout: 1
module Conf;

public record P(X: int);

public class Program
  public static method Main(): int
    var s := new Dictionary<P, int>(); s.Add(new P(1), 2);
    var d := new Dictionary<P, int>();
    for var e in s do d.Add(e); end for;
    Console.WriteLine(d.Count);
    return 0;
  end Main;
end Program;
