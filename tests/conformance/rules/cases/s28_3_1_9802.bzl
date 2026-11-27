//! case: s28_3_1_9802
//! doc: spec
//! section: 28.3.1
//! title: an `owned` parameter consumed by a `[move q]` literal element and not read afterwards is accepted
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 22.3, 15.4
//! expect: run
//! stdout: 7
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe h02_param_owned_ok). Accepting
//!   twin of s28_3_1_9801: nothing reads q after the move; the method returns 7.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Two2(owned xs: OwningArray<Pt>, v: int)
    using var hold := move xs;
  end Two2;

  public static method PO(owned q: Pt): int
    Program.Two2([move q], 1);
    return 7;
  end PO;

  public static method Main(): int
    Console.WriteLine(Program.PO(new Pt(3)));
    return 0;
  end Main;
end Program;
