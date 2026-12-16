//! case: s9_9711
//! doc: spec
//! section: 9
//! title: a ref write through a copy of a nested record's function-typed field
//!   leaves the source unchanged
//! rule: Records have value semantics: assignment copies the value.
//! cites: 9, 22.3
//! expect: run
//! output: 6
//!   2
//! issue: 10657
//! notes: Harvested from the r47 rev-c-hB review (#10657, probe issue repro 1).
module Conf;
// trace: var c := b copies the whole nested value; Mut(ref c.Inner.F) writes the copy's component only: c.Inner.F(1) = 6; b.Inner.F(1) = 2.
public record B1
  public F: (int) -> int := lambda(x: int) => x + 1;
end B1;

public record Outer
  public Inner: B1 := new B1();
end Outer;
public class Program
  public static method Mut(ref f: (int) -> int)
    f := lambda(x: int) => x + 5;
  end Mut;

  public static method Main()
    var b := new Outer();
    var c := b;
    Mut(ref c.Inner.F);
    Console.WriteLine(c.Inner.F(1));
    Console.WriteLine(b.Inner.F(1));
  end Main;
end Program;
