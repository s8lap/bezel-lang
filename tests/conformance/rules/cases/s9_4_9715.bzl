//! case: s9_4_9715
//! doc: spec
//! section: 9.4
//! title: a member storing the receiver's string field in a class field leaves it
//!   readable
//! rule: For the whole activation `this` denotes that value — its own bytes, the
//!   references it holds included, though not the objects those references name
//! cites: 9.4, 9.7
//! expect: run
//! output: 3
//!   r2
//! issue: 10729
//! notes: Harvested from the r47 rev-m21 review and the m21 producer's candidates
//!   (#10729 (conservative-escape control), probe s02).
module Conf;
// trace: each Take stores that iteration's this.T into h.kept and returns 1: total is 3; the last store is r2, still readable after the loop ends and the records are gone.
public class Holder
  public kept: string;
  public constructor(v: string)
    this.kept := v;
  end constructor;
end Holder;
public record Rec(N: int, T: string)
  public method Keep(h: Holder): int
    h.kept := this.T;
    return 1;
  end Keep;
end Rec;
public class Program
  static method Take(e: Rec, h: Holder): int
    return e.Keep(h);
  end Take;
  public static method Main()
    var total := 0;
    var h := new Holder("init");
    for var i in 0 ..< 3 do
      var r := new Rec(i, $"r{i}");
      total := total + Take(r, h);
    end for;
    Console.WriteLine(total);
    Console.WriteLine(h.kept);
  end Main;
end Program;
