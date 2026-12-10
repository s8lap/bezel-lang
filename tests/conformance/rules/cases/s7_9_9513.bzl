//! case: s7_9_9513
//! doc: spec
//! section: 7.9
//! title: an inline-array auto-property of class elements assigned in the
//!   constructor is admitted
//! rule: A field of `[N]T` at a non-defaultable element type (a non-nullable
//!   class type is the common case), and `[N owned]T` in every form, requires
//!   an explicit initializer or assignment in every constructor like any
//!   other non-defaultable field.
//! cites: 7.9, 22.7, 23.1
//! expect: run
//! stdout: 3
//! issue: 10527
//! notes: Harvested from the rev-m71 (cand_d) review (corpus-candidates).
module Conf;
// trace: The constructor assigns P := [c, c, c] on every path, which satisfies the requirement (7.9); the
//   assignment is the backing field's (22.7). b.P[1] is c and its tag is the initializer value 3: prints 3.

public class Cell
  public tag: int := 3;
end Cell;

public class Box
  public property P: [3]Cell;

  public constructor(c: Cell)
    P := [c, c, c];
  end constructor;
end Box;

public class Program
  public static method Main()
    using var c := new Cell();
    var b := new Box(c);
    Console.WriteLine(b.P[1].tag);
  end Main;
end Program;
