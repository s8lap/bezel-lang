//! case: s29_2_9811
//! doc: spec
//! section: 29.2
//! title: the iteration variable over a `Drain()` is owned and can be moved
//! rule: The iteration variable `x` is a plain owned local, not a `using var`.
//! cites: 29.2, 28.3.7, 28.3
//! expect: run
//! stdout: 3
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). Accepting twin of
//!   s29_2_9810: the source is expressed at IOwningEnumerable<T> (`.Drain()`), the owning
//!   path. Trace: elements 1 and 2; each is moved into `y`; s is 1 + 2 = 3.
//!   The array is bound first, since a loop source may not borrow from a temporary (§39.4).
module Conf;
import System;

public class Res
  public V: int;

  public constructor(v: int)
    this.V := v;
  end constructor;
end Res;

public class Program
  public static method MakeArr(): owned OwningArray<Res>
    return [new Res(1), new Res(2)];
  end MakeArr;

  public static method Run(): int
    var s := 0;
    using var arr := MakeArr();
    for var x in arr.Drain() do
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
