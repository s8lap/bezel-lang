//! case: s7_5_7908
//! doc: spec
//! section: 7.5
//! title: a ?. extension call inside a generic method and inside the block itself resolves per instantiation
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5
//! expect: run
//! output: s0
//!   1.5
//!   s1
//!   2.5
module Conf;

import System;
import System.Collections.Generic;

extension Array<E>
  public method Pick(i: int): E
    return this[i];
  end Pick;

  public method LastOne(): E?
    return this?.Pick(this.Count - 1);
  end LastOne;
end extension;

public class Program
  public static method Get<T>(xs: Array<T>?): T?
    return xs?.Pick(0);
  end Get;

  public static method Main(): int
    var a: Array<string> := ["s0", "s1"];
    var b: Array<double> := [1.5, 2.5];
    var r := Get<string>(a);
    var q := Get<double>(b);
    Console.WriteLine(r ?? "null");
    Console.WriteLine((q ?? -1.0).ToString());
    var l1 := a?.LastOne();
    var l2 := b?.LastOne();
    Console.WriteLine(l1 ?? "null");
    Console.WriteLine((l2 ?? -1.0).ToString());
    return 0;
  end Main;
end Program;
