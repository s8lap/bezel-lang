//! case: s29_2_9813
//! doc: spec
//! section: 29.2
//! title: the iteration variable over `Drain()` of an owning collection is owned and can be
//!   moved
//! rule: The iteration variable `x` is a **plain owned local**, not a `using var`.
//! cites: 29.2, 28.3.7, 28.3
//! expect: run
//! stdout: 3
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). Accepting twin of
//!   s29_2_9812. Trace: Drain() yields the two owned elements; s is 1 + 2 = 3.
module Conf;
import System;

public class Res
  public V: int;

  public constructor(v: int)
    this.V := v;
  end constructor;
end Res;

public class Program

  public static method Run(): int
    var s := 0;
    using var xs: OwningArray<Res> := [new Res(1), new Res(2)];
    for var x in xs.Drain() do
      var y := move x;
      s := s + y.V;
    end for;
    return s;
  end Run;

  public static method Main(): int
    Console.WriteLine(Run());
    return 0;
  end Main;
end Program;
