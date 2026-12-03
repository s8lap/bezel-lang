//! case: s26_5_1_2033
//! doc: spec
//! section: 26.5.1
//! title: a defaulted trailing formal does not demote the more specific Array block
//! rule: So for a receiver of type `Array<int>`: `extension Array<T>` (substituted head `Array<int>`) is more specific than `extension IEnumerable<T>` (substituted head `IEnumerable<int>`)
//! cites: 22.5, 26.5.1, 22.6
//! expect: run
//! output: 12
//! notes: Harvested from the #10195 review (rev-c72, probe f). Both candidates fill the one default, so the tie-break does not separate them and
//!     specificity decides: the Array block returns f("ab", 10) = 12 (the IEnumerable block would return 4 + 10 = 14).
module Conf;

import System;
import System.Collections.Generic;

extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R, extra: int := 0): R return f(this[0], u); end Two;
end extension;

extension IEnumerable<E>
  public method Two<U, R>(u: U, f: (string, U) -> R, extra: int := 0): R return f("enum", u); end Two;
end extension;

public class Program
  public static method Main()
    var xs: Array<string> := ["ab"];
    Console.WriteLine(xs.Two(10, lambda(e, u) => e.Length + u).ToString());
  end Main;
end Program;
