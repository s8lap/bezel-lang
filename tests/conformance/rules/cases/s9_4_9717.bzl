//! case: s9_4_9717
//! doc: spec
//! section: 9.4
//! title: a by-value record parameter read by one member and stored by another
//!   behaves as written
//! rule: For the whole activation `this` denotes that value — its own bytes, the
//!   references it holds included, though not the objects those references name
//! cites: 9.4, 9.7
//! expect: run
//! output: 8
//!   x21
//! issue: 10729
//! notes: Harvested from the r47 rev-m21 review and the m21 producer's candidates
//!   (#10729 (conservative-escape control), probe s26).
module Conf;
// trace: x01 / x11 / x21: Read gives 2, 1, 2; Escape returns 1 and stores this.T; each Take returns 1 + n = 3, 2, 3; total is 8; the last stored string is x21.
public class Holder
  public kept: string;
  public constructor(v: string)
    this.kept := v;
  end constructor;
end Holder;
public record Rec(N: int, T: string)
  public method Read(): int
    return this.T.IndexOf("1");
  end Read;
  public method Escape(h: Holder): int
    h.kept := this.T;
    return 1;
  end Escape;
end Rec;
public class Program
  static method Take(e: Rec, h: Holder): int
    var n := e.Read();
    return e.Escape(h) + n;
  end Take;
  public static method Main()
    var total := 0;
    var h := new Holder("init");
    for var i in 0 ..< 3 do
      var r := new Rec(i, $"x{i}1");
      total := total + Take(r, h);
    end for;
    Console.WriteLine(total);
    Console.WriteLine(h.kept);
  end Main;
end Program;
