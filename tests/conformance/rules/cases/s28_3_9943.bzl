//! case: s28_3_9943
//! doc: spec
//! section: 28.3
//! title: a fresh class minted at a bare type parameter slot of a static method on a static class is rejected
//! rule: a fresh owned value, or a borrow of an owned local, a `using var`, an `owned` parameter,
//!   or a temporary, is rejected
//! cites: 28.3
//! expect: reject
//! diagnostic: fresh owned value
//! issue: 9539
//! notes: Harvested from the #9539 review (r43-rev-m233-9539, probe c_static_via_class). The core
//!   shape is already s28_3_9826; this is a neighbouring spelling. The fresh Box minted by the
//!   lambda is returned through the declared bare type parameter, so callee-side admission
//!   rejects it. The generic static method sits on a separate static class.
module Conf;

public class Box
  private _v: int;

  public constructor(v: int)
    _v := v;
  end constructor;

  public method V(): int => _v;
end Box;

public static class Util
  public static method Apply<T>(f: () -> T): T => f();
end Util;

public class Program

  public static method Main()
    Console.WriteLine(Util.Apply(lambda() => new Box(3)).V());
  end Main;
end Program;
