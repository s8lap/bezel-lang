//! case: s7_9_9509
//! doc: spec
//! section: 7.9
//! title: an inline-array field of an enum element with no zero constant is
//!   rejected
//! rule: A field of `[N]T` at a non-defaultable element type (a non-nullable
//!   class type is the common case), and `[N owned]T` in every form, requires
//!   an explicit initializer or assignment in every constructor like any
//!   other non-defaultable field.
//! cites: 7.9, 15.1, 17.11
//! expect: reject
//! diagnostic: non-nullable field
//! notes: Harvested from the rev-m57 (cand_s7_9_i) review
//!   (corpus-candidates).
module Conf;
// trace: Color declares constants 1 and 2 only, so it has no zero-valued constant and is not defaultable
//   (17.11), hence `[2]Color` is not defaultable and the constructor assigns nothing: rejected.

public class Cell
  public tag: int := 3;
  public constructor()
  end constructor;
end Cell;

public enum Color
  Red := 1, Green := 2;
end Color;

public class Box
  public v: [2]Color;
  public constructor()
  end constructor;
end Box;

public class Program
  public static method Main()
    var b := new Box();
  end Main;
end Program;
