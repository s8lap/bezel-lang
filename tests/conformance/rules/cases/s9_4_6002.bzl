//! case: s9_4_6002
//! doc: spec
//! section: 9.4
//! title: a by-value record member returning this.S itself stores a string that outlives the record
//! rule: `this` binds a borrow of the receiver value
//! cites: 28.9, 28.3
//! expect: run
//! stdout: 204
//! notes: Harvested from the #10515 review (rev-m179, probe a5_ret_this_t). The member returns the receiver's own
//!   string field, so the stored string IS the record's payload: the use-after-release-prone shape.
module Conf;
// trace: 200 iterations return 1: 200. The last stores F() = this.S = "r199" (4 chars) in h.kept. 200 + 4 = 204.

public class Holder
  public kept: string;

  public constructor(v: string)
    this.kept := v;
  end constructor;
end Holder;

public record Rec(N: int, S: string)
  public method F(): string
    return this.S;
  end F;
end Rec;

public class Program
  public static method Take(e: Rec, h: Holder): int
    h.kept := e.F();
    return 1;
  end Take;

  public static method Main()
    var total := 0;
    using var h := new Holder("init");
    for var i in 0..<200 do
      var r := new Rec(i, $"r{i}");
      total := total + Take(r, h);
    end for;
    Console.WriteLine(total + h.kept.Length);
  end Main;
end Program;
