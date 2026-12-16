//! case: s9_4_6001
//! doc: spec
//! section: 9.4
//! title: a by-value record member's result built from this.S outlives the record
//! rule: `this` binds a borrow of the receiver value
//! cites: 28.9, 28.3
//! expect: run
//! stdout: 205
//! notes: Harvested from the #10515 review (rev-m179, probe a4_ret_concat). The string a member call on a by-value
//!   record parameter derives from this.S is stored beyond the call and read after the record's own scope ended;
//!   output only (a leak cannot be pinned here).
module Conf;
// trace: Take returns 1 on each of 200 iterations: 200. The last iteration (i = 199) stores F() = "r199" + "z" =
// "r199z" (5 chars) in h.kept, which outlives r. total + h.kept.Length = 200 + 5 = 205.

public class Holder
  public kept: string;

  public constructor(v: string)
    this.kept := v;
  end constructor;
end Holder;

public record Rec(N: int, S: string)
  public method F(): string
    return this.S + "z";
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
