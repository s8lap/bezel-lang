//! case: s28_3_7_9608
//! doc: spec
//! section: 28.3.7
//! title: move of a local bound from ElementAt over an owning array is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4
//! expect: reject
//! diagnostic: borrow
//! issue: 9711
//! notes: Harvested from the #9711 review (rev/r04 shape). Stdlib 5 declares ElementAt(index: int): T and its member table
//!   says the result is "the element, sourced from the receiver": a borrow.
//!   The accepting twin is s28_3_7_9611 (the same borrow is only read).
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    using var xs: OwningArray<Pt> := [new Pt(1), new Pt(2)];
    var b := xs.ElementAt(0);
    using var y := move b;
    Console.WriteLine(y.v);
  end Main;
end Program;
