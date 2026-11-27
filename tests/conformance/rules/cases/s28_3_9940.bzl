//! case: s28_3_9940
//! doc: spec
//! section: 28.3
//! title: a fresh class minted at a bare type parameter slot reached through two generic layers is rejected
//! rule: a fresh owned value, or a borrow of an owned local, a `using var`, an `owned` parameter,
//!   or a temporary, is rejected
//! cites: 28.3
//! expect: reject
//! diagnostic: fresh owned value
//! issue: 9539
//! notes: Harvested from the #9539 review (r43-rev-m233-9539, probe c_two_layers). The core shape
//!   is already s28_3_9826; this is a neighbouring spelling. The fresh Box minted by the lambda
//!   is returned through the declared bare type parameter, so callee-side admission rejects it.
//!   Accepting twin s28_3_9946 declares the slot owned.
module Conf;

public class Box
  private _v: int;

  public constructor(v: int)
    _v := v;
  end constructor;

  public method V(): int => _v;
end Box;

public class Program
  static method Inner<T>(f: () -> T): T => f();
  static method Outer<U>(f: () -> U): U => Inner<U>(f);

  public static method Main()
    Console.WriteLine(Program.Outer(lambda() => new Box(3)).V());
  end Main;
end Program;
