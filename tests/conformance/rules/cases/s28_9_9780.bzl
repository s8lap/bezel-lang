//! case: s28_9_9780
//! doc: spec
//! section: 28.9
//! title: a method returning a function-typed field is passed as an argument and the field stays
//!   callable
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 22.1
//! expect: run
//! stdout: 2002
//! notes: Harvested from the #9553 review (r43-rev-c160-9553, probe a01_field_getter_arg). GetF returns
//!   the function value held in the field F; passing it to Apply does not transfer or release it,
//!   so F is still callable after 200 calls. 200 * Apply(F, 5) = 200 * 10 = 2000, plus F(1) = 2,
//!   total 2002. Leak-only: the output is the same before the fix; the row guards against an
//!   over-release.
module Conf;

public class Holder
  public F: (int) -> int := lambda(x: int) => x * 2;

  public method GetF(): (int) -> int => this.F;
end Holder;

public class Program

  public static method Apply(g: (int) -> int, v: int): int => g(v);

  public static method Main()
    using var h := new Holder();
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Apply(h.GetF(), 5);
    end for;
    t := t + h.F(1);
    Console.WriteLine(t);
  end Main;
end Program;
