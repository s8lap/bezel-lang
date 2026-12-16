//! case: s9_4_9712
//! doc: spec
//! section: 9.4
//! title: a member call on a by-value record parameter iterates the receiver's
//!   string field
//! rule: `this` binds a **borrow of the receiver value**.
//! cites: 9.4, 28.3
//! expect: run
//! output: 2
//!   3
//!   2
//! issue: 10729
//! notes: Harvested from the r47 rev-m21 review and the m21 producer's candidates
//!   (#10729, probe m5).
module Conf;
// trace: this.T is 101 / 111 / 121; the count of the character 1 is 2, 3, 2.
public record Rec(N: int, T: string)
  public method Ones(): int
    var n := 0;
    for var c in this.T do
      if c = '1' then
        n := n + 1;
      end if;
    end for;
    return n;
  end Ones;
end Rec;
public class Program
  static method Take(e: Rec): int
    return e.Ones();
  end Take;
  public static method Main()
    for var i in 0 ..< 3 do
      var r := new Rec(i, $"1{i}1");
      Console.WriteLine(Take(r));
    end for;
  end Main;
end Program;
