//! case: s9_4_9711
//! doc: spec
//! section: 9.4
//! title: a member call on a by-value record parameter returns a fresh Substring of
//!   the receiver's field
//! rule: `this` binds a **borrow of the receiver value**.
//! cites: 9.4, 28.3
//! expect: run
//! output: [01]
//!   [11]
//!   [21]
//! issue: 10729
//! notes: Harvested from the r47 rev-m21 review and the m21 producer's candidates
//!   (#10729, probe m3/m4).
module Conf;
// trace: this.T is x01 / x11 / x21; Substring(1) is the string from code-point index 1: 01, 11, 21, rendered inside brackets.
public record Rec(N: int, T: string)
  public method Tail(): string
    return this.T.Substring(1);
  end Tail;
end Rec;
public class Program
  static method Take(e: Rec): string
    return e.Tail();
  end Take;
  public static method Main()
    for var i in 0 ..< 3 do
      var r := new Rec(i, $"x{i}1");
      Console.WriteLine($"[{Take(r)}]");
    end for;
  end Main;
end Program;
