//! case: s28_3_9948
//! doc: spec
//! section: 28.3
//! title: a lambda at a bare type parameter slot instantiated at a value type is admitted
//! rule: Enforced **per instantiation category**
//! cites: 28.3, 3.6
//! expect: run
//! stdout: 42
//! issue: 9539
//! notes: Harvested from the #9539 review (r43-rev-m233-9539, probe a_int). The core shape is
//!   already s28_3_9826; this is a neighbouring spelling. The fresh Box minted by the lambda is
//!   returned through the declared bare type parameter, so callee-side admission rejects it. The
//!   callee-side admission is vacuous at a value substitution, so nothing is minted.
module Conf;

public class Box
  private _v: int;

  public constructor(v: int)
    _v := v;
  end constructor;

  public method V(): int => _v;
end Box;

public class Program
  static method Apply<T>(f: () -> T): T => f();

  public static method Main()
    Console.WriteLine(Program.Apply(lambda() => 42));
  end Main;
end Program;
