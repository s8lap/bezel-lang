//! case: s28_3_7_9603
//! doc: spec
//! section: 28.3.7
//! title: move of a two-hop alias of an element-read borrow at an owned argument is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4
//! expect: reject
//! diagnostic: borrow
//! issue: 9722
//! notes: Harvested from the #9722 review (the two-hop row). Each unmarked alias read is a borrow, so the call-site marker
//!   on d is the marker on a borrow, here at an `owned` argument rather than a local binding.
//!   The accepting twin is s28_3_7_9611 (the same borrow is only read).
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Take(owned p: Pt): int
    using var hold := move p;
    return hold.v;
  end Take;
  public static method Main()
    using var xs: OwningArray<Pt> := [new Pt(1), new Pt(2)];
    var b := xs[0];
    var c := b;
    var d := c;
    Console.WriteLine(Program.Take(move d));
  end Main;
end Program;
