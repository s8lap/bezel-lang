//! case: s28_3_1_9797
//! doc: spec
//! section: 28.3.1
//! title: a binding consumed by `[move p]` and reassigned on both branches is readable after the join
//! rule: after a K7.4 join to maybe-consumed the variable may not be read, borrowed from, or consumed, and may not flow around a loop back edge into any use
//! cites: 28.3.1, 28.3, 22.3
//! expect: run
//! stdout: 1
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe a09_if_both_reassign). Accepting
//!   twin of s28_3_1_9796: each branch consumes and then reassigns p, so p is owned on both
//!   incoming paths and the join is not maybe-consumed. Flag() is true, so the first branch ran
//!   and p.v is 1.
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

  public static method Flag(): bool => true;

  public static method Main(): int
    var p := new Pt(8);
    if Program.Flag() then
      Program.Two2([move p], 3);
      p := new Pt(1);
    else
      Program.Two2([move p], 4);
      p := new Pt(2);
    end if;
    Console.WriteLine(p.v);
    return 0;
  end Main;
end Program;
