//! case: l4_8_9961
//! doc: stdlib
//! section: 4.8
//! title: Dictionary.Contains(entry) is false when the stored value differs from entry.Value
//! rule: `Contains(entry)` is `true` iff the key is present **and** the stored value equals `entry.Value` under the type's standard equality
//! cites: 4.8
//! expect: run
//! stdout: n
//! issue: 10045
//! notes: Harvested from the #10045 review (rev-m70). The mismatch arm of the rule: an implementation that tests the key alone prints y.
module Conf;
// trace: the entry is a: 2; d holds a: 1, so the key is present but the stored value 1 does not equal entry.Value 2: Contains is false and prints n.

public class Program
  public static method Yn(b: bool): string
    if b then
      return "y";
    end if;
    return "n";
  end Yn;

  public static method Main()
    var d := new Dictionary<string, int>();
    d.Add("a", 1);
    var o := new Dictionary<string, int>();
    o.Add("a", 2);
    for var e in o do
      Console.WriteLine(Program.Yn(d.Contains(e)));
    end for;
  end Main;
end Program;
