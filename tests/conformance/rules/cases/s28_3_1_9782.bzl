//! case: s28_3_1_9782
//! doc: spec
//! section: 28.3.1
//! title: a lambda argument that does not mention the consumed binding is admitted after an owning
//!   literal
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 28.3, 22.5, 27.5
//! expect: run
//! stdout: 6
//! notes: Harvested from the #9669 review (r43-rev-c158-9669, lambda that does not mention p).
//!   Accepting twin of s28_3_1_9781 with the lambda body reduced to a constant: nothing reads p
//!   after the literal consumed it. Result Count + f() = 1 + 5 = 6.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Fn(owned xs: OwningArray<Pt>, f: () -> int): int
    using var hold := move xs;
    return hold.Count + f();
  end Fn;

  public static method Main(): int
    var p := new Pt(8);
    var r := Program.Fn([p], lambda() => 5);
    Console.WriteLine(r);
    return 0;
  end Main;
end Program;
