//! case: s28_3_9942
//! doc: spec
//! section: 28.3
//! title: a fresh class minted at a bare type parameter slot instantiated at an interface is rejected
//! rule: a fresh owned value, or a borrow of an owned local, a `using var`, an `owned` parameter,
//!   or a temporary, is rejected
//! cites: 28.3
//! expect: reject
//! diagnostic: fresh owned value
//! issue: 9539
//! notes: Harvested from the #9539 review (r43-rev-m233-9539, probe c_iface). The core shape is
//!   already s28_3_9826; this is a neighbouring spelling. The fresh Box minted by the lambda is
//!   returned through the declared bare type parameter, so callee-side admission rejects it. The
//!   admission is per instantiation category and an interface substitution is in the reference
//!   category.
module Conf;

public class Box
  private _v: int;

  public constructor(v: int)
    _v := v;
  end constructor;

  public method V(): int => _v;
end Box;

public interface IV
  method V(): int;
end IV;

public class Impl: IV
  public method V(): int => 1;
end Impl;

public class Program
  static method Apply<T>(f: () -> T): T => f();

  public static method Main()
    Console.WriteLine(Program.Apply<IV>(lambda() => new Impl()).V());
  end Main;
end Program;
