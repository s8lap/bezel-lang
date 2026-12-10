//! case: s7_9_9505
//! doc: spec
//! section: 7.9
//! title: an owning inline-array field of a nullable class element is
//!   defaultable (all-null slots)
//! rule: a field of type `[N]T?`, `[N owned]T?`, or `[N]T` at a defaultable
//!   `T` satisfies the must-initialize rule vacuously and is implicitly
//!   initialized per slot
//! cites: 7.9, 15.1, 17.11
//! expect: run
//! stdout: True
//! notes: Harvested from the rev-m57 (cand_s7_9_e) review
//!   (corpus-candidates).
module Conf;
// trace: `[2 owned]Cell?` is defaultable and all-null: b.v[1] = null prints True.

public class Cell
  public tag: int := 3;
  public constructor()
  end constructor;
end Cell;

public class Box
  public v: [2 owned]Cell?;
  public constructor()
  end constructor;
end Box;

public class Program
  public static method Main()
    using var b := new Box();
    Console.WriteLine(b.v[1] = null);
  end Main;
end Program;
