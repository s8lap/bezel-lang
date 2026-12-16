//! case: s9_4_9714
//! doc: spec
//! section: 9.4
//! title: a fresh Substring result of a by-value record parameter's member stays
//!   valid after the loop
//! rule: `this` binds a **borrow of the receiver value**.
//! cites: 9.4, 28.3
//! expect: run
//! output: 21
//! issue: 10729
//! notes: Harvested from the r47 rev-m21 review and the m21 producer's candidates
//!   (#10729, probe m13).
module Conf;
// trace: the loop runs i = 0, 1, 2; last is overwritten each time with Substring(1) of x{i}1; after the loop last is 21.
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
    var last := "none";
    for var i in 0 ..< 3 do
      var r := new Rec(i, $"x{i}1");
      last := Take(r);
    end for;
    Console.WriteLine(last);
  end Main;
end Program;
