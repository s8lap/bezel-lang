//! case: s28_9_9782
//! doc: spec
//! section: 28.9
//! title: an override returning a function-typed field passed as an argument leaves the field callable
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 22.1
//! expect: run
//! stdout: 2002
//! notes: Harvested from the #9553 review (r43-rev-c160-9553, probe a05_virtual_override_field_arg).
//!   Run takes a Base; the call b.Get() dispatches to Derived.Get, which returns the field F (x *
//!   2). 200 * 10 = 2000, plus F(1) = 2, total 2002. Leak-only on base.
module Conf;

public class Base
  public virtual method Get(): (int) -> int => lambda(x: int) => x;
end Base;

public class Derived: Base
  public F: (int) -> int := lambda(x: int) => x * 2;

  public override method Get(): (int) -> int => this.F;
end Derived;

public class Program

  public static method Apply(g: (int) -> int, v: int): int => g(v);

  public static method Run(b: Base): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Apply(b.Get(), 5);
    end for;
    return t;
  end Run;

  public static method Main()
    using var d := new Derived();
    var t := Program.Run(d);
    t := t + d.F(1);
    Console.WriteLine(t);
  end Main;
end Program;
