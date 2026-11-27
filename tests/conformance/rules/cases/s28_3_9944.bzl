//! case: s28_3_9944
//! doc: spec
//! section: 28.3
//! title: a fresh class minted at a bare type parameter slot of a generic class method is rejected
//! rule: a fresh owned value, or a borrow of an owned local, a `using var`, an `owned` parameter,
//!   or a temporary, is rejected
//! cites: 28.3
//! expect: reject
//! diagnostic: fresh owned value
//! issue: 9539
//! notes: Harvested from the #9539 review (r43-rev-m233-9539, probe c_genclass_genmethod). The
//!   core shape is already s28_3_9826; this is a neighbouring spelling. The fresh Box minted by
//!   the lambda is returned through the declared bare type parameter, so callee-side admission
//!   rejects it. The receiver h is a plain owned local that the program never disposes only
//!   because Holder is trivial-dispose.
module Conf;

public class Box
  private _v: int;

  public constructor(v: int)
    _v := v;
  end constructor;

  public method V(): int => _v;
end Box;

public class Holder<A>
  public method Take<T>(f: () -> T): T => f();
end Holder;

public class Program

  public static method Main()
    var h := new Holder<int>();
    Console.WriteLine(h.Take(lambda() => new Box(3)).V());
  end Main;
end Program;
