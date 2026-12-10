//! case: s7_9_9501
//! doc: spec
//! section: 7.9
//! title: an inline-array field of a non-nullable class element with no
//!   assignment is rejected
//! rule: A field of `[N]T` at a non-defaultable element type (a non-nullable
//!   class type is the common case), and `[N owned]T` in every form, requires
//!   an explicit initializer or assignment in every constructor like any
//!   other non-defaultable field.
//! cites: 7.9, 15.1, 17.11
//! expect: reject
//! diagnostic: non-nullable field
//! notes: Harvested from the rev-m57 (cand_s7_9_a) review
//!   (corpus-candidates).
module Conf;
// trace: Cell is a non-nullable class, so `[3]Cell` is not defaultable (17.11), and the constructor does not
//   assign v: rejected at the constructor.

public class Cell
  public tag: int := 3;
  public constructor()
  end constructor;
end Cell;

public class Box
  public v: [3]Cell;
  public constructor()
  end constructor;
end Box;

public class Program
  public static method Main()
    var b := new Box();
  end Main;
end Program;
