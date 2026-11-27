//! case: s22_5_9720
//! doc: spec
//! section: 22.5
//! title: an earlier argument reading a binding runs before the literal argument that consumes it
//! rule: left to right as written, for positional and named arguments alike
//! cites: 22.5, 28.3.1, 15.4
//! expect: run
//! stdout: 9
//! notes: Harvested from the #9649 review (r43-rev-c147-9649, keep list: earlier-read accepts). The read
//!   of `p.v` is the FIRST argument, so it runs while `p` is still owned; the literal `[p]` then
//!   consumes it. The result is Count + v = 1 + 8 = 9. Accepting twin of s28_3_1_9750 (arguments
//!   swapped).
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Two(v: int, xs: owned OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count + v;
  end Two;

  public static method Main(): int
    var p := new Pt(8);
    var r := Program.Two(p.v, [p]);
    Console.WriteLine(r);
    return 0;
  end Main;
end Program;
