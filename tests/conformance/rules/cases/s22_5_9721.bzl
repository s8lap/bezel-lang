//! case: s22_5_9721
//! doc: spec
//! section: 22.5
//! title: named arguments written read-first run in textual order, so the read precedes the consuming literal
//! rule: naming an argument changes which parameter it binds to, never when it runs
//! cites: 22.5, 28.3.1, 15.4
//! expect: run
//! stdout: 9
//! notes: Harvested from the #9649 review (r43-rev-c147-9649, probe a12/a15/m18 named-earlier shapes). The
//!   call names its arguments `v := p.v` first and `xs := [p]` second. Evaluation follows the order
//!   written, whichever parameter each binds to, so `p.v` is read while `p` is owned and the literal
//!   then consumes it: 1 + 8 = 9. Accepting twin of s28_3_1_9754.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Two(xs: owned OwningArray<Pt>, v: int): int
    using var hold := move xs;
    return hold.Count + v;
  end Two;

  public static method Main(): int
    var p := new Pt(8);
    var r := Program.Two(v := p.v, xs := [p]);
    Console.WriteLine(r);
    return 0;
  end Main;
end Program;
