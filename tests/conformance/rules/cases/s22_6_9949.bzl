//! case: s22_6_9949
//! doc: spec
//! section: 22.6
//! title: an exact element beats a converting one even when the exact candidate fills a default
//! rule: a candidate applicable without filling any default is preferred over a candidate that
//!   fills one or more, provided the no-defaults candidate is better-or-equal at every
//!   supplied-argument position under the ranking above.
//! cites: 22.5
//! expect: run
//! output: first
//! issue: 10652
//! notes: The candidate without a default converts at the literal, so the tie-break does not apply
//!   and the exact candidate wins. The compiler runs the second.
module Conf;
import System;
import System.Collections;
public class C
  public method F(xs: Array<int>, m: int := 0)
    Console.WriteLine("first");
  end F;
  public method F(xs: Array<double>)
    Console.WriteLine("second");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    c.F([5]);
    return 0;
  end Main;
end Program;
