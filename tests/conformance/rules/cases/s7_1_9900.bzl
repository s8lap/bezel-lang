//! case: s7_1_9900
//! doc: spec
//! section: 7.1
//! title: a case with a function arm and a null arm does not initialise a non-nullable function local
//! rule: `string` and `string?` are distinct types. The compiler enforces the distinction at every assignment,
//!   parameter pass, and return.
//! cites: 7.1, 19, 20, 27.2
//! expect: reject
//! diagnostic: nullable
//! notes: Harvested from the #9430 review (r43-rev-m181-9430, p10_explicit; the first line of that probe is the
//!   accepting form). The null arm makes the case's type ((int) -> int)? (20, 19); 27.2 gives the nullable
//!   function type its own spelling, and 7.1 enforces the nullable/non-nullable distinction at every
//!   assignment. Accepting twin: s20_9902 (the same shape bound to an inferred nullable local).
module Conf;

public class Holder
  public F: (int) -> int;
  public NF: ((int) -> int)? := null;

  public constructor()
    F := lambda(x: int): int => x + 100;
  end constructor;
end Holder;

public class Program
  public static method Main()
    var k := 0;
    var h := new Holder();
    var a: (int) -> int := (case k of 0 => h.F, _ => null);
  end Main;
end Program;
