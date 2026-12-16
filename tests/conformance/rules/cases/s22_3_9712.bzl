//! case: s22_3_9712
//! doc: spec
//! section: 22.3
//! title: an out argument naming a copy's function-typed field delivers the callee's
//!   value to the copy only
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 9
//! expect: run
//! output: 6
//!   2
//! issue: 10656
//! notes: Harvested from the r47 rev-c-hB review (#10656, probe issue repro).
module Conf;
// trace: var c := b copies the record (9.1); Fill assigns its out slot x + 5 and on normal return the value is copied to the recipient c.F: c.F(1) = 6; b is a separate value: b.F(1) = 2.
public record B1
  public F: (int) -> int := lambda(x: int) => x + 1;
end B1;

public class Program
  public static method Fill(out f: (int) -> int)
    f := lambda(x: int) => x + 5;
  end Fill;
  public static method Main()
    var b := new B1();
    var c := b;
    Fill(out c.F);
    Console.WriteLine(c.F(1));
    Console.WriteLine(b.F(1));
  end Main;
end Program;
