//! case: s28_3_1_9754
//! doc: spec
//! section: 28.3.1
//! title: named arguments written literal-first run in that order, so the read follows the consuming literal
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 22.5, 15.4
//! expect: reject
//! diagnostic: already moved out
//! notes: Harvested from the #9649 review (r43-rev-c147-9649, named-argument reordering). The call names
//!   `xs := [p]` first and `v := p.v` second. Naming changes which parameter an argument binds to,
//!   never when it runs: the literal is evaluated first and consumes `p`, and the later `p.v` is a
//!   read of a moved-from binding (K3.1). Only the argument order differs from the accepting twin
//!   s22_5_9721.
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
    var r := Program.Two(xs := [p], v := p.v);
    Console.WriteLine(r);
    return 0;
  end Main;
end Program;
