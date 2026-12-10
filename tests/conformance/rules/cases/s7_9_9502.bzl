//! case: s7_9_9502
//! doc: spec
//! section: 7.9
//! title: an owning inline-array field of non-nullable class elements needs
//!   assignment in every constructor
//! rule: A field of `[N]T` at a non-defaultable element type (a non-nullable
//!   class type is the common case), and `[N owned]T` in every form, requires
//!   an explicit initializer or assignment in every constructor like any
//!   other non-defaultable field.
//! cites: 7.9, 15.1, 17.11
//! expect: reject
//! diagnostic: non-nullable field
//! notes: Harvested from the rev-m57 (cand_s7_9_b) review
//!   (corpus-candidates).
module Conf;
// trace: `[2 owned]Cell` requires an assignment in every constructor; the second constructor Box() assigns
//   nothing, so it is rejected there (the first constructor assigns v).

public class Cell
  public tag: int := 3;
  public constructor()
  end constructor;
end Cell;

public class Box
  public v: [2 owned]Cell;
  public constructor(n: int)
    v := [new Cell(), new Cell()];
  end constructor;
  public constructor()
  end constructor;
end Box;

public class Program
  public static method Main()
    using var b := new Box(1);
  end Main;
end Program;
