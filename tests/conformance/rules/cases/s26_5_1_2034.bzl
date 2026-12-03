//! case: s26_5_1_2034
//! doc: spec
//! section: 26.5.1
//! title: two blocks with identical substituted heads and defaulted formals stay ambiguous
//! rule: candidates with **identical substituted heads** never auto-rank
//! cites: 26.5, 26.5.1, 22.6
//! expect: reject
//! diagnostic: ambiguous
//! notes: Harvested from the #10195 review (rev-c72, probe g, reworked: the review probe declared the same signature in two same-head blocks,
//!     which is a duplicate-signature error of its own, §26.6; this version uses the spec example's `IEnumerable<T>` / `IEnumerable<int>`
//!     pair, whose heads coincide after substitution at an Array<int> receiver). Both fill the default, so the call is ambiguous.
module Conf;

import System;
import System.Collections.Generic;

extension IEnumerable<E>
  public method Two<U>(u: U, f: (int, U) -> int, extra: int := 0): int return f(1, u); end Two;
end extension;

extension IEnumerable<int>
  public method Two<U>(u: U, f: (int, U) -> int, extra: int := 0): int return f(2, u); end Two;
end extension;

public class Program
  public static method Main()
    var xs: Array<int> := [5];
    Console.WriteLine(xs.Two(10, lambda(e, u) => e * 2 + u).ToString());
  end Main;
end Program;
