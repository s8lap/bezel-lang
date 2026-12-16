//! case: s9_4_9710
//! doc: spec
//! section: 9.4
//! title: a member call on a by-value record parameter reads the receiver's string
//!   field through IndexOf
//! rule: `this` binds a **borrow of the receiver value**.
//! cites: 9.4, 28.3
//! expect: run
//! output: 2
//!   1
//!   2
//! issue: 10729
//! notes: Harvested from the r47 rev-m21 review and the m21 producer's candidates
//!   (#10729, probe m2).
module Conf;
// trace: the receiver is the by-value parameter e; this.T is the receiver's own string, x01 / x11 / x21; IndexOf("1") is the code-point index of the first 1: 2, 1, 2 (stdlib 9.6 String.IndexOf).
public record Rec(N: int, T: string)
  public method F(): int
    return this.T.IndexOf("1");
  end F;
end Rec;

public class Program
  static method Take(e: Rec): int
    return e.F();
  end Take;
  public static method Main()
    for var i in 0 ..< 3 do
      var r := new Rec(i, $"x{i}1");
      Console.WriteLine(Take(r));
    end for;
  end Main;
end Program;
