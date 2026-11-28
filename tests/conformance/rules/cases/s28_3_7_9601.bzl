//! case: s28_3_7_9601
//! doc: spec
//! section: 28.3.7
//! title: move of a const local bound from an element read is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4
//! expect: reject
//! diagnostic: borrow
//! issue: 9722
//! notes: Harvested from the #9722 review (r43-rev-c185ff-9711, the #9722 repro). The indexer read xs[0] on an owning
//!   collection is a borrow (28.3.4, "Indexer access"), `const` binds it without an obligation, and 28.3.7 names the
//!   marker on a borrow as a spelling error: there is nothing to transfer.
//!   The accepting twin is s28_3_7_9611 (the same borrow is only read).
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    using var xs: OwningArray<Pt> := [new Pt(1), new Pt(2)];
    const b := xs[0];
    using var y := move b;
    Console.WriteLine(y.v);
  end Main;
end Program;
