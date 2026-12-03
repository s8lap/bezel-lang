//! case: s7_5_7904
//! doc: spec
//! section: 7.5
//! title: a ?. chain over extension members lifts each step through the receiver binding
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5
//! expect: run
//! output: bcd
//!   3
//!   2.5
module Conf;

import System;
import System.Collections.Generic;

extension Array<E>
  public method Pick(i: int): E
    return this[i];
  end Pick;

  public method Self(): Array<E>
    return this;
  end Self;
end extension;

public class Program
  public static method Main(): int
    var xs: Array<string>? := ["a", "bcd"];
    var r := xs?.Self()?.Pick(1);
    Console.WriteLine(r ?? "null");
    var n := xs?.Self()?.Pick(1)?.Length;
    Console.WriteLine((n ?? -1).ToString());
    var ds: Array<double>? := [1.5, 2.5];
    var q := ds?.Self()?.Pick(1);
    Console.WriteLine((q ?? -1.0).ToString());
    return 0;
  end Main;
end Program;
