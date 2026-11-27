//! case: s28_3_1_9800
//! doc: spec
//! section: 28.3.1
//! title: reading a binding after a `[move p]` literal element in a bare method call consumed it is rejected
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 22.3, 15.4
//! expect: reject
//! diagnostic: moved out
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe n01_method_recv). The receiver
//!   spelling of s28_3_1_9790: s.Take([move p], 3) is a bare member-call statement with an
//!   `owned` formal.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Sink
  public method Take(owned xs: OwningArray<Pt>, v: int)
    using var hold := move xs;
  end Take;
end Sink;

public class Program

  public static method Main(): int
    using var s := new Sink();
    var p := new Pt(8);
    s.Take([move p], 3);
    Console.WriteLine(p.v);
    return 0;
  end Main;
end Program;
