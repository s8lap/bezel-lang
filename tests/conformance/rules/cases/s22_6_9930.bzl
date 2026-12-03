//! case: s22_6_9930
//! doc: spec
//! section: 22.6
//! title: a member applicable without filling a default beats the defaulted one in the same block
//! rule: a candidate applicable **without filling any default** is preferred over a candidate that fills one or more
//! cites: 22.5, 22.6, 26.5.1
//! expect: run
//! output: 15
//! notes: Harvested from the #10195 review (rev-c72, probe e, reworked so the two members return different values: the review probe returned
//!     the same value from both and could not tell the tie-break). Trace: the call supplies two arguments; the first member needs no default,
//!     the second fills `extra`; the first is preferred, so f(5, 10) = 15, not 115.
module Conf;

import System;
import System.Collections.Generic;

extension Array<E>
  public method Pick<U>(u: U, f: (E, U) -> int): int return f(this[0], u); end Pick;
  public method Pick<U>(u: U, f: (E, U) -> int, extra: int := 0): int return f(this[0], u) + 100; end Pick;
end extension;

public class Program
  public static method Main()
    var xs: Array<int> := [5];
    Console.WriteLine(xs.Pick(10, lambda(e, u) => e + u).ToString());
  end Main;
end Program;
