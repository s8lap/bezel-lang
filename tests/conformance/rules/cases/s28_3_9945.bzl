//! case: s28_3_9945
//! doc: spec
//! section: 28.3
//! title: a fresh class minted at a class-constrained bare type parameter slot is rejected
//! rule: a fresh owned value, or a borrow of an owned local, a `using var`, an `owned` parameter,
//!   or a temporary, is rejected
//! cites: 28.3
//! expect: reject
//! diagnostic: fresh owned value
//! issue: 9539
//! notes: Harvested from the #9539 review (r43-rev-m233-9539, probe a_class_constraint_mint). The
//!   core shape is already s28_3_9826; this is a neighbouring spelling. The fresh Box minted by
//!   the lambda is returned through the declared bare type parameter, so callee-side admission
//!   rejects it. The class constraint leaves the slot's declared return a bare type parameter.
module Conf;

public class Box
  private _v: int;

  public constructor(v: int)
    _v := v;
  end constructor;

  public method V(): int => _v;
end Box;

public class Program
  static method Apply<T>(f: () -> T): T where T: class => f();

  public static method Main()
    Console.WriteLine(Program.Apply(lambda() => new Box(2)).V());
  end Main;
end Program;
