//! case: s28_9_9783
//! doc: spec
//! section: 28.9
//! title: a null-forgiven nullable function-typed field getter passed as an argument leaves it callable
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 22.1, 7.8
//! expect: run
//! stdout: 2002
//! notes: Harvested from the #9553 review (r43-rev-c160-9553, probe a07_bang_nullable_field_arg). GetN
//!   returns the nullable function value in NF; h.GetN()! is a non-null function passed to Apply.
//!   200 * 10 = 2000, plus NF!(1) = 2, total 2002. Leak-only on base.
module Conf;

public class Holder
  public NF: ((int) -> int)? := lambda(x: int) => x * 2;

  public method GetN(): ((int) -> int)? => this.NF;
end Holder;

public class Program

  public static method Apply(g: (int) -> int, v: int): int => g(v);

  public static method Main()
    using var h := new Holder();
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Apply(h.GetN()!, 5);
    end for;
    t := t + h.NF!(1);
    Console.WriteLine(t);
  end Main;
end Program;
