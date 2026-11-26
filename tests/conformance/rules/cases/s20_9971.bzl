//! case: s20_9971
//! doc: spec
//! section: 20
//! title: an if-expression with two fresh arms in an owning literal element is accepted (twin)
//! rule: owned arms meet to owned, borrowed arms to borrowed with unioned source constraints, mixed arms
//!   are rejected
//! cites: 20, 28.3, 15.4
//! expect: run
//! output: 1
//! issue: 8498
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Take(owned x: OwningArray<Pt>): int
    using var hold := move x;
    return hold.Count;
  end Take;

  public static method Main()
    var i := 0;
    var arr: OwningArray<Pt> := [(if i mod 2 = 0 then new Pt(1) else new Pt(2))];
    Console.WriteLine(Program.Take(move arr));
  end Main;
end Program;
