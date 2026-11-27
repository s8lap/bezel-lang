//! case: s28_3_9905
//! doc: spec
//! section: 28.3
//! title: a field read of the owned local in an earlier argument precedes the literal that consumes it
//! rule: the read transfers ownership out of `x` and `x` takes the
//! cites: 28.3, 28.3.4, 22.5
//! expect: run
//! stdout: 2
//! notes: Harvested from the #9579 review (r43-rev-c129-9579-ff, t01_order_read_before). Arguments evaluate
//!   left to right (22.5): `p.v` is read while `p` is still owned, then `[p]` consumes it. Two3 returns
//!   Count + n = 1 + 1 = 2. Accepting twin of s28_3_9906.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Two3(n: int, x: owned OwningArray<Pt>): int
    using var h := move x;
    return h.Count + n;
  end Two3;

  public static method Main(): int
    var p := new Pt(1);
    Console.WriteLine(Program.Two3(p.v, [p]));
    return 0;
  end Main;
end Program;
