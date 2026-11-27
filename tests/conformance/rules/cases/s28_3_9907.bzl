//! case: s28_3_9907
//! doc: spec
//! section: 28.3
//! title: the same owned local in two literals of one call is rejected at the second
//! rule: a later read is an error until reassigned
//! cites: 28.3, 28.3.4, 28.3.1
//! expect: reject
//! diagnostic: already moved out
//! notes: Harvested from the #9579 review (r43-rev-c129-9579-ff, s07_two_literals_same_local). The first
//!   `[p]` consumes `p`; the second `[p]` reads it moved-from. Accepting twin: s28_3_9904 (one literal).
module Conf;

public class Pt
  public v: int;
  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Two2(x: owned OwningArray<Pt>, y: owned OwningArray<Pt>): int
    using var h := move x;
    using var g := move y;
    return h.Count + g.Count;
  end Two2;

  public static method Main(): int
    var p := new Pt(1);
    Console.WriteLine(Program.Two2([p], [p]));
    return 0;
  end Main;
end Program;
