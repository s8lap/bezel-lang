//! case: s28_3_7_9604
//! doc: spec
//! section: 28.3.7
//! title: move of a local bound from OwningDictionary.GetOrNull is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4
//! expect: reject
//! diagnostic: borrow
//! issue: 9711
//! notes: Harvested from the #9711 review (the #9711 repro). Stdlib 4.9 declares GetOrNull as "a borrow of the stored value,
//!   the indexer's get posture"; a call whose declared return is not `owned` is classified Borrowed (28.3.4, any-call
//!   row), and `!` keeps the borrow.
//!   The accepting twin is s28_3_7_9611 (the same borrow is only read).
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var b := d.GetOrNull("k")!;
    using var y := move b;
    Console.WriteLine(y.v);
  end Main;
end Program;
