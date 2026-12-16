//! case: s9_4_6003
//! doc: spec
//! section: 9.4
//! title: a by-value record member storing an interpolation of this.S into a class field leaves a valid string
//! rule: `this` binds a borrow of the receiver value
//! cites: 28.9, 28.3
//! expect: run
//! stdout: 204
//! notes: Harvested from the #10515 review (rev-m179, probe a6_assign_field). The store happens INSIDE the record's
//!   member body, through a class-typed parameter, so a borrow of the receiver's payload is stored beyond the
//!   call.
module Conf;
// trace: Each Take returns Store's 1: 200. The last Store assigns $"{this.S}" = "r199" (4 chars). 200 + 4 = 204.

public class Holder
  public kept: string;

  public constructor(v: string)
    this.kept := v;
  end constructor;
end Holder;

public record Rec(N: int, S: string)
  public method Store(h: Holder): int
    h.kept := $"{this.S}";
    return 1;
  end Store;
end Rec;

public class Program
  public static method Take(e: Rec, h: Holder): int
    return e.Store(h);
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
