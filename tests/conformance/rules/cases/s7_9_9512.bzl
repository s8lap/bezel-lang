//! case: s7_9_9512
//! doc: spec
//! section: 7.9
//! title: an inline-array auto-property assigned on only one constructor path
//!   is rejected
//! rule: A field of `[N]T` at a non-defaultable element type (a non-nullable
//!   class type is the common case), and `[N owned]T` in every form, requires
//!   an explicit initializer or assignment in every constructor like any
//!   other non-defaultable field.
//! cites: 7.9, 22.7, 23.1
//! expect: reject
//! diagnostic: non-nullable field
//! issue: 10527
//! notes: Harvested from the rev-m71 (cand_b) review (corpus-candidates).
module Conf;
// trace: `[3]Cell` requires an assignment in every constructor (7.9), on every normal exit path. The
//   auto-property assignment is the backing field's assignment (22.7) but happens only under `if f`: the path
//   with f false leaves it unassigned: rejected. Twin: s7_9_9513 (unconditional assignment).

public class Cell
  public tag: int := 3;
end Cell;

public class Box
  public property P: [3]Cell;

  public constructor(c: Cell, f: bool)
    if f then
      P := [c, c, c];
    end if;
  end constructor;
end Box;

public class Program
  public static method Main()
    using var c := new Cell();
    var b := new Box(c, false);
    Console.WriteLine("ok");
  end Main;
end Program;
