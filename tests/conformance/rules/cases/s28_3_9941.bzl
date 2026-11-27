//! case: s28_3_9941
//! doc: spec
//! section: 28.3
//! title: a fresh class minted at a nullable bare type parameter slot is rejected like the plain slot
//! rule: a fresh owned value, or a borrow of an owned local, a `using var`, an `owned` parameter,
//!   or a temporary, is rejected
//! cites: 28.3, 28.3.6
//! expect: reject
//! diagnostic: fresh owned value
//! issue: 9539
//! notes: Harvested from the #9539 review (r43-rev-m233-9539, probe c_nullable). The core shape
//!   is already s28_3_9826; this is a neighbouring spelling. The fresh Box minted by the lambda
//!   is returned through the declared bare type parameter, so callee-side admission rejects it.
//!   Keying reads the declared return with nullability stripped, so T? is the same row as T.
module Conf;

public class Box
  private _v: int;

  public constructor(v: int)
    _v := v;
  end constructor;

  public method V(): int => _v;
end Box;

public class Program
  static method Apply<T>(f: () -> T?): T? => f();

  public static method Main()
    var r := Program.Apply<Box>(lambda() => new Box(3));
    if r <> null then
      Console.WriteLine(r.V());
    end if;
  end Main;
end Program;
