//! case: s7_5_7906
//! doc: spec
//! section: 7.5
//! title: a ?. call of a method-generic extension infers the method parameter from a lambda over E
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5
//! expect: run
//! output: 2
//!   2
module Conf;

import System;
import System.Collections.Generic;

extension Array<E>
  public method Map<U>(f: (E) -> U): owned Array<U>
    var r := new Array<U>();
    for var x in this do
      r.Add(f(x));
    end for;
    return r;
  end Map;
end extension;

public class Program
  public static method Main(): int
    var xs: Array<string>? := ["a", "bcd"];
    using var m := xs?.Map(lambda(s) => s.Length);
    Console.WriteLine((m?.Count ?? -1).ToString());
    var m1 := m?.Count;
    Console.WriteLine((m1 ?? -1).ToString());
    return 0;
  end Main;
end Program;
