//! case: s22_3_9710
//! doc: spec
//! section: 22.3
//! title: a ref argument naming a record local's function-typed field exposes the
//!   callee's write to the caller
//! rule: A `ref` argument naming a mutable local or writable field is a true alias:
//!   callee writes are visible through the caller's location immediately
//! cites: 22.3
//! expect: run
//! output: 6
//! issue: 10425
//! notes: Harvested from the r47 rev-c-hB review (#10425, #10657 family, probe
//!   cc_g02).
module Conf;
// trace: Mut(ref c.F) aliases c.F; the callee's store replaces it with x + 5, visible at once through c.F; c.F(1) is 1 + 5 = 6.
public record B1
  public F: (int) -> int := lambda(x: int) => x + 1;
end B1;

public class Program
  public static method Mut(ref f: (int) -> int)
    f := lambda(x: int) => x + 5;
  end Mut;

  public static method Main()
    var c := new B1();
    Mut(ref c.F);
    Console.WriteLine(c.F(1));
  end Main;
end Program;
