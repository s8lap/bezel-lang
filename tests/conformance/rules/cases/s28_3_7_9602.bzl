//! case: s28_3_7_9602
//! doc: spec
//! section: 28.3.7
//! title: move of a plain alias of an element-read borrow is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4
//! expect: reject
//! diagnostic: borrow
//! issue: 9722
//! notes: Harvested from the #9722 review. `var c := b;` is an unmarked read of a named binding in a local binding
//!   position, which 28.3.7 makes a borrow, so c borrows the same element and `move c` is the marker on a borrow.
//!   The accepting twin is s28_3_7_9611 (the same borrow is only read).
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    using var xs: OwningArray<Pt> := [new Pt(1), new Pt(2)];
    var b := xs[0];
    var c := b;
    using var y := move c;
    Console.WriteLine(y.v);
  end Main;
end Program;
