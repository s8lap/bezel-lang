//! case: s7_9_9507
//! doc: spec
//! section: 7.9
//! title: an inline-array field of a record element with a non-nullable class
//!   component is rejected
//! rule: A field of `[N]T` at a non-defaultable element type (a non-nullable
//!   class type is the common case), and `[N owned]T` in every form, requires
//!   an explicit initializer or assignment in every constructor like any
//!   other non-defaultable field.
//! cites: 7.9, 15.1, 17.11
//! expect: reject
//! diagnostic: non-nullable field
//! notes: Harvested from the rev-m57 (cand_s7_9_g) review
//!   (corpus-candidates).
module Conf;
// trace: Holder has a non-nullable class component, so it is not defaultable (17.11 "a record any of whose
//   declared fields is not defaultable"), so `[2]Holder` is not defaultable and the constructor does not
//   assign it: rejected.

public class Cell
  public tag: int := 3;
  public constructor()
  end constructor;
end Cell;

public record Holder(C: Cell);

public class Box
  public v: [2]Holder;
  public constructor()
  end constructor;
end Box;

public class Program
  public static method Main()
    var b := new Box();
  end Main;
end Program;
