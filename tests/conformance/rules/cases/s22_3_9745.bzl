//! case: s22_3_9745
//! doc: spec
//! section: 22.3
//! title: a ref argument over a missing dictionary key raises from the getter and writes nothing back
//! rule: for `ref`, the getter is called once to produce the callee's slot value
//! cites: 22.3, 28.9
//! expect: run
//! output: 200
//!   0
//! notes: Harvested from the #9606 review (r43-rev-c148-9606, probe r10_dictmiss). For `ref` the getter
//!   runs once to produce the slot value; stdlib 4.8: the indexer `dict[key]` raises
//!   KeyNotFoundException when the key is absent. So every call raises before the callee runs (200
//!   caught), no setter call follows, and the dictionary stays empty (Count 0). A getter that
//!   inserted a default, or a setter run after the failed getter, would leave keys behind.
module Conf;

public class Program
  public static method Bump(ref s: string, t: string)
    s := s + t;
  end Bump;

  public static method Main(): int
    var d := new Dictionary<string, string>();
    var n := 0;
    for var i in 0 ..< 200 do
      try
        Bump(ref d["k" + i.ToString()], "c");
      catch
        Exception => do n := n + 1; end,
      end try;
    end for;
    Console.WriteLine(n);
    Console.WriteLine(d.Count);
    return 0;
  end Main;
end Program;
