//! case: s27_7_1_9901
//! doc: spec
//! section: 27.7.1
//! title: two evaluations of a method reference over a narrowed nullable record
//!   compare unequal, 200 times
//! rule: has no receiver identity: two separate evaluations compare **unequal**
//!   (each holds a distinct copy)
//! cites: 27.7.1, 27.6, 7.4
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9386 review (r43-rev-m206-9386, probe
//!   p06_nullable_value_recv). Trace per Make(Pt): `o.Sum = g` false (a lambda
//!   never equals a method reference); `o.Sum = o.Sum` false (separate
//!   evaluations, each its own copy); `o.Sum <> g` true (+1); `s = o.Sum` false
//!   (s holds an earlier copy); 1 per call, and Make(null) is 0; 200 iterations,
//!   200. The leak side of the review is not observable here.
module Conf;

import System;

public record Pt(x: int, y: int)
  public method Sum(): int => x + y;
end Pt;

public class Program
  static method Make(o: Pt?): int
    var t := 0;
    if o <> null then
      var g := lambda(): int => 1;
      if o.Sum = g then t := t + 100; end if;
      if o.Sum = o.Sum then t := t + 1; end if;
      if o.Sum <> g then t := t + 1; end if;
      var s: () -> int := o.Sum;
      if s = o.Sum then t := t + 1; end if;
    end if;
    return t;
  end Make;

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Make(new Pt(3, 4)) + Make(null);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
