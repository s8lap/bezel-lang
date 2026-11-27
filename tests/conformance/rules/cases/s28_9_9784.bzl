//! case: s28_9_9784
//! doc: spec
//! section: 28.9
//! title: a method returning one of two function-typed fields by condition is passed as an argument
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 22.1
//! expect: run
//! stdout: 2505
//! notes: Harvested from the #9553 review (r43-rev-c160-9553, probe a13_conditional_fields_arg). Pick
//!   returns F (x * 2) or G (x * 3) by its condition; i < 100 selects F. 100 * 10 + 100 * 15 =
//!   2500, plus F(1) + G(1) = 2 + 3 = 5, total 2505. Leak-only on base.
module Conf;

public class Holder
  public F: (int) -> int := lambda(x: int) => x * 2;
  public G: (int) -> int := lambda(x: int) => x * 3;

  public method Pick(c: bool): (int) -> int => (if c then this.F else this.G);
end Holder;

public class Program

  public static method Apply(g: (int) -> int, v: int): int => g(v);

  public static method Main()
    using var h := new Holder();
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Apply(h.Pick(i < 100), 5);
    end for;
    t := t + h.F(1) + h.G(1);
    Console.WriteLine(t);
  end Main;
end Program;
