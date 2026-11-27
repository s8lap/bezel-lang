//! case: s28_3_1_9803
//! doc: spec
//! section: 28.3.1
//! title: a `[p.Clone()]` literal element leaves p owned and readable
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 15.4
//! expect: run
//! stdout: 8
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe a04_clone_elem). The element is a
//!   fresh `owned` call result, not a consume of p, so p keeps its value. Guards against a fix
//!   that treats every literal element in a bare-statement call as a consume of its root binding.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;

  public method Clone(): owned Pt
    return new Pt(this.v);
  end Clone;
end Pt;

public class Program
  public static method Two2(owned xs: OwningArray<Pt>, v: int)
    using var hold := move xs;
  end Two2;

  public static method Main(): int
    var p := new Pt(8);
    Program.Two2([p.Clone()], 3);
    Console.WriteLine(p.v);
    return 0;
  end Main;
end Program;
