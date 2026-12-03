//! case: s26_5_1_2030
//! doc: spec
//! section: 26.5.1
//! title: the Array block is picked and the lambda returns its first parameter
//! rule: So for a receiver of type `Array<int>`: `extension Array<T>` (substituted head `Array<int>`) is more specific than `extension IEnumerable<T>` (substituted head `IEnumerable<int>`)
//! cites: 26.5, 26.5.1, 22.6
//! expect: run
//! output: ab
//! notes: Harvested from the #10195 review (rev-c72, probe b). Trace: the Array block wins (substituted head is the proper subtype), so
//!     f("ab", 10) = "ab". The IEnumerable block would print enum.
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
    Console.WriteLine(xs.Two(10, lambda(e, u): string => e).ToString());
  end Main;
end Program;
