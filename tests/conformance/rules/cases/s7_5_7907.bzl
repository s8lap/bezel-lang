//! case: s7_5_7907
//! doc: spec
//! section: 7.5
//! title: a ?. call of an extension returning E? substitutes the block parameter in the nullable return
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5
//! expect: run
//! output: q
//!   3.5
module Conf;

import System;
import System.Collections.Generic;

extension Array<E>
  public method FirstOr(d: E?): E?
    if this.Count > 0 then
      return this[0];
    end if;
    return d;
  end FirstOr;
end extension;

public class Program
  public static method Main(): int
    var xs: Array<string>? := ["q", "r"];
    var r := xs?.FirstOr(null);
    Console.WriteLine(r ?? "null");
    var ds: Array<double>? := [3.5];
    var q := ds?.FirstOr(null);
    Console.WriteLine((q ?? -1.0).ToString());
    return 0;
  end Main;
end Program;
