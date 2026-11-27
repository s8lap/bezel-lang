//! case: s28_3_1_9783
//! doc: spec
//! section: 28.3.1
//! title: a later argument reading a binding the nested owning literal did not consume is admitted
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 28.3, 22.5, 15.4
//! expect: run
//! stdout: 4
//! notes: Harvested from the #9669 review (r43-rev-c158-9669, probe h_accept_other_binding, nested
//!   spelling). Same call shape as s28_3_1_9780, but the later argument reads q, which no literal
//!   consumed; only p is moved. Result Count + q.v = 1 + 3 = 4.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Wrap(owned xs: OwningArray<Pt>): owned OwningArray<Pt>
    return xs;
  end Wrap;

  public static method Two(owned xs: OwningArray<Pt>, v: int): int
    using var hold := move xs;
    return hold.Count + v;
  end Two;

  public static method Main(): int
    var p := new Pt(8);
    using var q := new Pt(3);
    var r := Program.Two(Program.Wrap([p]), q.v);
    Console.WriteLine(r);
    return 0;
  end Main;
end Program;
