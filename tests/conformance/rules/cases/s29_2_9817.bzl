//! case: s29_2_9817
//! doc: spec
//! section: 29.2
//! title: an owned iteration variable moved inside a nested loop over a borrowing source is
//!   accepted
//! rule: The iteration variable `x` is a **plain owned local**, not a `using var`.
//! cites: 29.2, 28.3.7, 28.3
//! expect: run
//! stdout: 9
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). The review's f03 probe:
//!   the inner loop iterates the borrowing path and only reads, the outer variable stays
//!   owned and is moved after it. Trace: per outer element the inner loop adds 3; the
//!   outer adds 1 then 2; s is 3 + 3 + 1 + 2 = 9.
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
      using var ys: OwningArray<Res> := [new Res(3)];
      for var w in ys do
        s := s + w.V;
      end for;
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
