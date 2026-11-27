//! case: s28_3_9947
//! doc: spec
//! section: 28.3
//! title: a lambda at a bare type parameter slot that returns a plain parameter borrow is admitted
//! rule: a capture- or plain-parameter-sourced borrow is admitted
//! cites: 28.3
//! expect: run
//! stdout: 5
//! issue: 9539
//! notes: Harvested from the #9539 review (r43-rev-m233-9539, probe a_borrow_param). The core
//!   shape is already s28_3_9826; this is a neighbouring spelling. The fresh Box minted by the
//!   lambda is returned through the declared bare type parameter, so callee-side admission
//!   rejects it. The lambda returns its own plain parameter, a borrow of the argument b.
module Conf;

public class Box
  private _v: int;

  public constructor(v: int)
    _v := v;
  end constructor;

  public method V(): int => _v;
end Box;

public class Program
  static method Apply<T>(x: T, f: (T) -> T): T => f(x);

  public static method Main()
    using var b := new Box(5);
    Console.WriteLine(Program.Apply<Box>(b, lambda(y) => y).V());
  end Main;
end Program;
