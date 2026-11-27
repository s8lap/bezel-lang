//! case: s29_2_9816
//! doc: spec
//! section: 29.2
//! title: the iteration variable of an owning iterator method's loop is owned and can be moved
//!   into a call
//! rule: The iteration variable `x` is a **plain owned local**, not a `using var`.
//! cites: 29.2, 28.3.7, 28.3
//! expect: run
//! stdout: 3
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). Owning-path admit with
//!   an iterator method source typed IOwningEnumerable<Res> (the review's d02 probe).
//!   Trace: Gen yields Res(1) and Res(2); each is moved into Take; s is 1 + 2 = 3.
module Conf;
import System;

public class Res
  public V: int;

  public constructor(v: int)
    this.V := v;
  end constructor;
end Res;

public class Program
  public static method Gen(): IOwningEnumerable<Res>
    yield return new Res(1);
    yield return new Res(2);
  end Gen;

  public static method Take(owned p: Res): int
    using var h := move p;
    return h.V;
  end Take;

  public static method Run(): int
    var s := 0;
    for var x in Gen() do
      s := s + Take(move x);
    end for;
    return s;
  end Run;

  public static method Main(): int
    Console.WriteLine(Run());
    return 0;
  end Main;
end Program;
