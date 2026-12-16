//! case: s9_9710
//! doc: spec
//! section: 9
//! title: a ref write through a copy of a record's function-typed field leaves the
//!   source unchanged
//! rule: Records have value semantics: assignment copies the value.
//! cites: 9, 22.3
//! expect: run
//! output: 6
//!   2
//! issue: 10425
//! notes: Harvested from the r47 rev-c-hB review (#10425, #10656 family, probe
//!   cc01).
module Conf;
// trace: var c := b copies the record; Mut(ref c.F) writes only c's field: c.F(1) = 1 + 5 = 6; b keeps its own default x + 1: b.F(1) = 2.
public record B1
  public F: (int) -> int := lambda(x: int) => x + 1;
end B1;

public class Program
  public static method Mut(ref f: (int) -> int)
    f := lambda(x: int) => x + 5;
  end Mut;

  public static method Main()
    var b := new B1();
    var c := b;
    Mut(ref c.F);
    Console.WriteLine(c.F(1));
    Console.WriteLine(b.F(1));
  end Main;
end Program;
