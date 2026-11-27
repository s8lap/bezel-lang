//! case: s22_5_9780
//! doc: spec
//! section: 22.5
//! title: a call argument reading a binding runs before the nested call whose literal consumes it
//! rule: left to right as written, for positional and named arguments alike
//! cites: 22.5, 28.3.1, 15.4
//! expect: run
//! stdout: 9
//! notes: Harvested from the #9669 review (r43-rev-c158-9669, admitting twin of
//!   h_reject_nested_literal_later_arg). Same program as s28_3_1_9780 with the two arguments
//!   swapped: p.v is the FIRST argument and runs while p is still owned, then Wrap([p]) consumes
//!   p. Result Count + v = 1 + 8 = 9.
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

  public static method Two(v: int, owned xs: OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count + v;
  end Two;

  public static method Main(): int
    var p := new Pt(8);
    var r := Program.Two(p.v, Program.Wrap([p]));
    Console.WriteLine(r);
    return 0;
  end Main;
end Program;
