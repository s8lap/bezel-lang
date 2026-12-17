//! case: s22_16_0034
//! doc: spec
//! section: 22.16
//! title: an interface member's requires clause checks the implementing
//!   member reached directly by class type
//! rule: An override or implementing member does not repeat the base or
//!   interface clauses; its invocations are checked against them wherever
//!   the member is reached, directly or by dispatch.
//! cites: 22.16
//! expect: run
//! output: 4
//!   violated
module Conf;

public interface IHalf
  method Half(x: int): int
    requires(x > 0);
end IHalf;

public class C : IHalf
  public method Half(y: int): int
    return y / 2;
  end Half;
end C;

public class Program
  public static method Main()
    var c := new C();
    Console.WriteLine(c.Half(8));
    try
      Console.WriteLine(c.Half(0));
    catch ContractViolationException =>
      Console.WriteLine("violated");
    end;
  end Main;
end Program;
