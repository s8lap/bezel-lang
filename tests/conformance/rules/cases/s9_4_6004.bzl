//! case: s9_4_6004
//! doc: spec
//! section: 9.4
//! title: a by-value record member returning this.S or a literal keeps the right string
//! rule: `this` binds a borrow of the receiver value
//! cites: 28.9, 28.3
//! expect: run
//! stdout: 204
//! notes: Harvested from the #10515 review (rev-m179, probe a7_ret_ternary). One return path hands back the
//!   receiver's payload, the other a literal.
module Conf;
// trace: 200 iterations return 1: 200. The last iteration has N = 199 > 5, so F returns this.S = "r199" (4 chars),
// stored in h.kept. 200 + 4 = 204.

public class Holder
  public kept: string;

  public constructor(v: string)
    this.kept := v;
  end constructor;
end Holder;

public record Rec(N: int, S: string)
  public method F(): string
    if this.N > 5 then
      return this.S;
    end if;
    return "s";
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
