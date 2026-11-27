//! case: s28_9_9785
//! doc: spec
//! section: 28.9
//! title: field-returning and fresh closure-returning calls nested in one call's arguments are passed
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 22.5
//! expect: run
//! stdout: 1602
//! notes: Harvested from the #9553 review (r43-rev-c160-9553, probe a19_nested_call_args). Apply2(g, h,
//!   v) is g(h(v)). Inner: Apply2(Mk(), GetF(), 1) = Mk(F(1)) = 2 + 1 = 3. Outer: Apply2(GetF(),
//!   Mk(), 3) = F(Mk(3)) = (3 + 1) * 2 = 8. 200 * 8 = 1600, plus F(1) = 2, total 1602. Leak-only
//!   on base.
module Conf;

public class Holder
  public F: (int) -> int := lambda(x: int) => x * 2;

  public method GetF(): (int) -> int => this.F;
end Holder;

public class Program
  public static method Apply2(g: (int) -> int, k: (int) -> int, v: int): int => g(k(v));

  public static method Mk(): (int) -> int => lambda(x: int) => x + 1;

  public static method Main()
    using var h := new Holder();
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Apply2(h.GetF(), Program.Mk(), Program.Apply2(Program.Mk(), h.GetF(), 1));
    end for;
    t := t + h.F(1);
    Console.WriteLine(t);
  end Main;
end Program;
