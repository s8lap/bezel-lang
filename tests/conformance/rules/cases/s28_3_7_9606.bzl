//! case: s28_3_7_9606
//! doc: spec
//! section: 28.3.7
//! title: move of a local bound from a user accessor returning a plain class type is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4
//! expect: reject
//! diagnostic: borrow
//! issue: 9711
//! notes: Harvested from the #9711 review (the user-accessor row). A call whose declared return is a plain concrete class
//!   type is Borrowed (28.3.4 any-call row, announcement table row 4).
//!   The accepting twin is s28_3_7_9611 (the same borrow is only read).
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Holder
  public owned P: Pt := new Pt(5);
  public method Get(): Pt return P; end Get;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    var b := h.Get();
    using var y := move b;
    Console.WriteLine(y.v);
  end Main;
end Program;
