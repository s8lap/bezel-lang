//! case: s5_1_9992
//! doc: spec
//! section: 5.1
//! title: ulong converts to decimal? at an Array index write
//! rule: `S` converts to `T?` via `S → T → T?`, so an `int` is admissible where a
//!   `long?` is expected.
//! cites: 7.2
//! expect: run
//! stdout: 18000000000000000000
//! notes: r49-11098 cand5_1_0008
module Conf;
import System;
public class P
  public static method Main(): int
    var x: ulong := 18000000000000000000UL;
    var a: Array<decimal?> := [null];
    a[0] := x;
    var r := a[0];
    if r is null then Console.WriteLine("null"); else Console.WriteLine(r!); end if;
    return 0;
  end Main;
end P;
