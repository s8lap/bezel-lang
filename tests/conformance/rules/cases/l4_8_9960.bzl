//! case: l4_8_9960
//! doc: stdlib
//! section: 4.8
//! title: Dictionary.Contains(entry) at the receiver's own K and V is true for a matching entry
//! rule: `Contains(entry)` is `true` iff the key is present **and** the stored value equals `entry.Value` under the type's standard equality
//! cites: 4.8
//! expect: run
//! stdout: y
//! issue: 10045
//! notes: Harvested from the #10045 review (rev-m70).
module Conf;
// trace: d holds a: 1 and the loop yields that very entry, so the key is present and the stored value 1 equals entry.Value: Contains is true and prints y.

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
    for var e in d do
      Console.WriteLine(Program.Yn(d.Contains(e)));
    end for;
  end Main;
end Program;
