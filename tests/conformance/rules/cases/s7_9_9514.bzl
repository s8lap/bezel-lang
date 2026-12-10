//! case: s7_9_9514
//! doc: spec
//! section: 7.9
//! title: inline-array auto-properties at int and at a nullable class element
//!   need no assignment
//! rule: a field of type `[N]T?`, `[N owned]T?`, or `[N]T` at a defaultable
//!   `T` satisfies the must-initialize rule vacuously and is implicitly
//!   initialized per slot
//! cites: 7.9, 17.11, 22.7, 23.1
//! expect: run
//! stdout: 0 True
//! notes: Harvested from the rev-m71 (cand_e) review (corpus-candidates).
module Conf;
// trace: `[3]int` and `[3]Cell?` are defaultable (17.11), so the must-initialize rule holds vacuously and the
//   slots are the zero value / null (7.9): b.A[1] = 0 and b.B[2] = null is True: prints "0 True".

public class Cell
  public tag: int := 3;
end Cell;

public class Box
  public property A: [3]int;
  public property B: [3]Cell?;

  public constructor()
  end constructor;
end Box;

public class Program
  public static method Main()
    var b := new Box();
    Console.WriteLine($"{b.A[1]} {b.B[2] = null}");
  end Main;
end Program;
