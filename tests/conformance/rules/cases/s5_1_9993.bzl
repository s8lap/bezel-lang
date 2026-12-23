//! case: s5_1_9993
//! doc: spec
//! section: 5.1
//! title: int? converts to double? at a Dictionary literal value
//! rule: `S?` implicitly converts to `T?` whenever `S` implicitly converts to `T` — a
//!   present value converts by the underlying conversion, `null` converts to
//!   `null`
//! cites: 7.2
//! expect: run
//! stdout: -2000000001
//! notes: r49-11098 cand5_1_0019
module Conf;
import System;
import System.Collections.Generic;
public class P
  public static method Main(): int
    var x: int? := -2000000001;
    var d: Dictionary<int, double?> := [1: x];
    var r := d[1];
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end P;
