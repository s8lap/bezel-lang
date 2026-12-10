//! case: s7_9_9511
//! doc: spec
//! section: 7.9
//! title: an inline-array auto-property of non-nullable class elements, never
//!   assigned, is rejected
//! rule: A field of `[N]T` at a non-defaultable element type (a non-nullable
//!   class type is the common case), and `[N owned]T` in every form, requires
//!   an explicit initializer or assignment in every constructor like any
//!   other non-defaultable field.
//! cites: 7.9, 22.7, 23.1
//! expect: reject
//! diagnostic: non-nullable field
//! issue: 10527
//! notes: Harvested from the rev-m71 (cand_a) review (corpus-candidates).
module Conf;
// trace: Cell is a non-nullable class, so `[3]Cell` is not defaultable (17.11) and requires an assignment in
//   every constructor (7.9). An auto-property is compiler-known storage: its assignment and read are the
//   backing field's (22.7, 23.1), so the backing field is a 7.9 field the constructor never assigns: rejected
//   at the constructor. Twin: s7_9_9513.

public class Cell
  public tag: int := 3;
end Cell;

public class Box
  public property P: [3]Cell;

  public constructor()
  end constructor;
end Box;

public class Program
  public static method Main()
    var b := new Box();
    Console.WriteLine("ok");
  end Main;
end Program;
