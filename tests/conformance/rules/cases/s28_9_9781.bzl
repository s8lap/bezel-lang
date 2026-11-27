//! case: s28_9_9781
//! doc: spec
//! section: 28.9
//! title: an interface method returning a function-typed field passed as an argument leaves it callable
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 22.1
//! expect: run
//! stdout: 2002
//! notes: Harvested from the #9553 review (r43-rev-c160-9553, probe a04_interface_field_arg). The
//!   interface spelling of s28_9_9780: Run receives the implementation through IGet and passes
//!   p.Get() to Apply. 200 * 10 = 2000, plus F(1) = 2, total 2002. Leak-only on base.
module Conf;

public interface IGet
  method Get(): (int) -> int;
end IGet;

public class Impl: IGet
  public F: (int) -> int := lambda(x: int) => x * 2;

  public method Get(): (int) -> int => this.F;
end Impl;

public class Program

  public static method Apply(g: (int) -> int, v: int): int => g(v);

  public static method Run(p: IGet): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Apply(p.Get(), 5);
    end for;
    return t;
  end Run;

  public static method Main()
    using var h := new Impl();
    var t := Program.Run(h);
    t := t + h.F(1);
    Console.WriteLine(t);
  end Main;
end Program;
