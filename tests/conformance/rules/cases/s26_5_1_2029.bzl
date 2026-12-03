//! case: s26_5_1_2029
//! doc: spec
//! section: 26.5.1
//! title: an Array<string> receiver picks the Array block and its lambda types against the element
//! rule: So for a receiver of type `Array<int>`: `extension Array<T>` (substituted head `Array<int>`) is more specific than `extension IEnumerable<T>` (substituted head `IEnumerable<int>`)
//! cites: 26.5, 26.5.1, 22.6
//! expect: run
//! output: 12
//! notes: Harvested from the #10195 review (rev-c72, probe a). Trace: both blocks match; Array<string> is a proper subtype of IEnumerable<string>,
//!     so the Array block wins and returns f("ab", 10) = 2 + 10. The IEnumerable block would return f("enum", 10) = 14.
module Conf;

import System;
import System.Collections.Generic;

extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this[0], u); end Two;
end extension;

extension IEnumerable<E>
  public method Two<U, R>(u: U, f: (string, U) -> R): R return f("enum", u); end Two;
end extension;

public class Program
  public static method Main()
    var xs: Array<string> := ["ab"];
    Console.WriteLine(xs.Two(10, lambda(e, u): int => e.Length + u).ToString());
  end Main;
end Program;
