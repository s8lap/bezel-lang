//! case: s7_5_7903
//! doc: spec
//! section: 7.5
//! title: a nested ?. extension call in an argument binds its own block parameter apart from the outer call
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5
//! expect: run
//! output: bcd
//!   1
module Conf;

import System;
import System.Collections.Generic;

extension Array<E>
  public method Pick(i: int): E
    return this[i];
  end Pick;
end extension;

public class Program
  public static method Main(): int
    var xs: Array<string>? := ["a", "bcd"];
    var ws: Array<int>? := [1, 1];
    var r := xs?.Pick(ws?.Pick(0) ?? 0);
    Console.WriteLine(r ?? "null");
    var r2 := ws?.Pick((xs?.Pick(1)?.Length ?? 0) - 2);
    Console.WriteLine((r2 ?? -1).ToString());
    return 0;
  end Main;
end Program;
