//! case: s28_3_1_9790
//! doc: spec
//! section: 28.3.1
//! title: reading a binding after a `[move p]` literal element consumed it in a bare call is rejected
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 22.3, 15.4
//! expect: reject
//! diagnostic: moved out
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe r01_bare). Two2([move p], 3) is a
//!   bare expression statement; the `move` element consumes p (K3.1 owning-collection slot via an
//!   `owned` argument), so the next statement's p.v reads a moved-from binding. Deleting the
//!   Console.WriteLine line leaves a legal file. Accepting twin: s28_3_1_9791 (reassigned first).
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

  public static method Main(): int
    var p := new Pt(8);
    Program.Two2([move p], 3);
    Console.WriteLine(p.v);
    return 0;
  end Main;
end Program;
