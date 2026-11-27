//! case: s28_3_1_9796
//! doc: spec
//! section: 28.3.1
//! title: reading a binding consumed by a `[move p]` literal element on one branch only is rejected
//! rule: after a K7.4 join to maybe-consumed the variable may not be read, borrowed from, or consumed, and may not flow around a loop back edge into any use
//! cites: 28.3.1, 28.3, 22.3
//! expect: reject
//! diagnostic: consumed
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe r03_if_maybe). The `if` has no
//!   else, so after the join p is moved-from on one path and still owned on the other: maybe-
//!   consumed, and a read is an error. The condition comes from a static method so the file needs
//!   no input. Accepting twin: s28_3_1_9797 (both branches reassign).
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
    end if;
    Console.WriteLine(p.v);
    return 0;
  end Main;
end Program;
