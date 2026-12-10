//! case: s7_9_9503
//! doc: spec
//! section: 7.9
//! title: an inline-array field of a nullable class element is defaultable
//!   and needs no constructor assignment
//! rule: a field of type `[N]T?`, `[N owned]T?`, or `[N]T` at a defaultable
//!   `T` satisfies the must-initialize rule vacuously and is implicitly
//!   initialized per slot
//! cites: 7.9, 15.1, 17.11
//! expect: run
//! stdout: True
//! notes: Harvested from the rev-m57 (cand_s7_9_c) review
//!   (corpus-candidates).
module Conf;
// trace: `[3]Cell?` is defaultable, so Box() need not assign it and every slot is null: b.v[0] = null prints
//   True.

public class Cell
  public tag: int := 3;
  public constructor()
  end constructor;
end Cell;

public class Box
  public v: [3]Cell?;
  public constructor()
  end constructor;
end Box;

public class Program
  public static method Main()
    var b := new Box();
    Console.WriteLine(b.v[0] = null);
  end Main;
end Program;
