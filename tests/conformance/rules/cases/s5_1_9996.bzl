//! case: s5_1_9996
//! doc: spec
//! section: 5.1
//! title: ulong converts to decimal? at a property write
//! rule: `S` converts to `T?` via `S → T → T?`, so an `int` is admissible where a
//!   `long?` is expected.
//! cites: 7.2
//! expect: run
//! stdout: 18000000000000000000
//! notes: r49-11098 cand5_1_0033
module Conf;
import System;
public class K
  public property A: decimal?;
end K;
public class P
  public static method Main(): int
    var x: ulong := 18000000000000000000UL;
    var o := new K();
    o.A := x;
    var r := o.A;
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end P;
