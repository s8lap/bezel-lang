//! case: s9_4_9713
//! doc: spec
//! section: 9.4
//! title: a member call on a by-value record parameter may return the receiver's own
//!   string field
//! rule: `this` binds a **borrow of the receiver value**.
//! cites: 9.4, 28.3
//! expect: run
//! output: <r0>
//!   <r1>
//!   <r2>
//! issue: 10729
//! notes: Harvested from the r47 rev-m21 review and the m21 producer's candidates
//!   (#10729, probe m6).
module Conf;
// trace: Name returns this.T, the string the record was built with: r0, r1, r2.
public record Rec(N: int, T: string)
  public method Name(): string
    return this.T;
  end Name;
end Rec;
public class Program
  static method Take(e: Rec): string
    return e.Name();
  end Take;
  public static method Main()
    for var i in 0 ..< 3 do
      var r := new Rec(i, $"r{i}");
      Console.WriteLine($"<{Take(r)}>");
    end for;
  end Main;
end Program;
