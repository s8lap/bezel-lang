//! case: s28_3_9946
//! doc: spec
//! section: 28.3
//! title: a fresh class minted at an owned function slot of a generic method is admitted and caller-owned
//! rule: `owned T` → **Owned** (row 1)
//! cites: 28.3
//! expect: run
//! stdout: 3
//! issue: 9539
//! notes: Harvested from the #9539 review (r43-rev-m233-9539, probe a_ownedret_ownedslot_inf).
//!   The core shape is already s28_3_9826; this is a neighbouring spelling. The fresh Box minted
//!   by the lambda is returned through the declared bare type parameter, so callee-side admission
//!   rejects it. The accepting twin of the rejections above: the slot's declared return is owned
//!   T, which is an owned production.
module Conf;

public class Box
  private _v: int;

  public constructor(v: int)
    _v := v;
  end constructor;

  public method V(): int => _v;
end Box;

public class Program
  static method Apply<T>(f: () -> owned T): owned T => f();

  public static method Main()
    using var b := Program.Apply(lambda() => new Box(3));
    Console.WriteLine(b.V());
  end Main;
end Program;
