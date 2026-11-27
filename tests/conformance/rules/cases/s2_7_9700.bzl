//! case: s2_7_9700
//! doc: spec
//! section: 2.7
//! title: a static method called through a type alias head resolves against the aliased type's members
//! rule: the rest of the chain resolves against that type's members, declared or inherited
//! cites: 2.7, 22.12
//! expect: run
//! stdout: 1
//! notes: Harvested from the #9651 review (r43-rev-c149-9651, probe dot_alias). `HA` is a type alias
//!   declared in the module, so the chain head `HA` resolves to a type and `S` resolves against that
//!   type's static members. Control for the `?.` static-through-instance refusal: a type-name head is
//!   never an instance receiver.
module Conf;

public class H
  public static method S(x: int): int => x;
end H;

type HA := H;

public class Program
  public static method Main(): int
    Console.WriteLine(HA.S(1));
    return 0;
  end Main;
end Program;
