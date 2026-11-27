//! case: s28_3_1_9794
//! doc: spec
//! section: 28.3.1
//! title: moving the same binding twice inside one collection literal argument is rejected
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 22.3, 15.4
//! expect: reject
//! diagnostic: moved out
//! notes: Harvested from the #9670 review (r43-rev-c166-9670, probe u06_move_p_twice_literal).
//!   Whichever element is evaluated second moves an already moved-from p, so the verdict does not
//!   depend on the order the elements are evaluated in. Accepting twin: s28_3_1_9795 (two
//!   distinct bindings).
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

  public static method Main(): int
    var p := new Pt(8);
    Program.Two2([move p, move p], 3);
    return 0;
  end Main;
end Program;
