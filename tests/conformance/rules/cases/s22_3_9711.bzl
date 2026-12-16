//! case: s22_3_9711
//! doc: spec
//! section: 22.3
//! title: a ref argument naming a class instance's function-typed field shows the
//!   caller the callee's write
//! rule: A `ref` argument naming a mutable local or writable field is a true alias:
//!   callee writes are visible through the caller's location immediately
//! cites: 22.3
//! expect: run
//! output: 6
//! issue: 10657
//! notes: Harvested from the r47 rev-c-hB review (#10657, probe cc_g03, non-nullable
//!   spelling).
module Conf;
// trace: Mut(ref c.F) aliases the class field; the callee's write is visible through c.F at once; c.F(1) is 1 + 5 = 6.
public class Cell
  public F: (int) -> int := lambda(x: int) => x + 1;
end Cell;
public class Program
  public static method Mut(ref f: (int) -> int)
    f := lambda(x: int) => x + 5;
  end Mut;

  public static method Main()
    var c := new Cell();
    Mut(ref c.F);
    Console.WriteLine(c.F(1));
  end Main;
end Program;
