//! case: s22_5_9790
//! doc: spec
//! section: 22.5
//! title: an argument reading a binding runs before a later `[move p]` literal argument consumes it
//! rule: left to right as written, for positional and named arguments alike
//! cites: 28.3.1, 22.5, 15.4
//! expect: run
//! stdout: 9
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe r07 (swapped)). Accepting twin of
//!   s28_3_1_9792: p.v is the FIRST argument and runs while p is still owned; then the literal
//!   consumes p. Result 1 + 8 = 9.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Two2b(v: int, owned xs: OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count + v;
  end Two2b;

  public static method Main(): int
    var p := new Pt(8);
    Console.WriteLine(Program.Two2b(p.v, [move p]));
    return 0;
  end Main;
end Program;
